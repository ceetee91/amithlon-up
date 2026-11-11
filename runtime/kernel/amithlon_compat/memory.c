// SPDX-License-Identifier: GPL-2.0-only
/* /dev/amithlon_ram: the emulator's view of physical memory.
 *
 * The emulator wants to map "physical memory" from /dev/mem, each piece at
 * the address equal to its offset: the Amiga's RAM, and one large window in
 * which it expects the memory of PCI cards. A modern kernel does not let
 * /dev/mem map RAM, and on a real machine the physical addresses the
 * emulator has in mind belong to the firmware and to Linux. The supervisor
 * therefore redirects those calls to this device, whose file offsets are
 * the offsets the emulator asked /dev/mem for. It is not part of the
 * original Amithlon interface. include/memory_map.h describes the two ways
 * the Amiga's RAM is provided; this file implements both.
 *
 *   Reserved   The boot command line kept Linux out of the classic ranges.
 *              The device maps the low bank, at its physical address; the
 *              emulator still gets the other ranges from /dev/mem itself.
 *   Allocated  The module takes two blocks of contiguous memory from Linux:
 *              16 MiB that stand for the first 16 MiB of the Amiga's
 *              address space, wherever they are, and the pool, which is
 *              mapped at its own physical address.
 *
 * Above the RAM, offsets AMITHLON_PCI_WINDOW_START to _END are the window
 * for PCI cards. The emulator maps all 1.5 GiB of it at once and never
 * looks at what is there. On a machine with 2 GiB of RAM or more a part of
 * it is ordinary memory that Linux uses, so the window is filled in page
 * by page as the emulator touches it: a page that belongs to a memory
 * region of a PCI card which no Linux driver has is that page of the card,
 * uncached; every other page is one spare page of RAM that nothing else
 * uses, so that a stray access neither faults nor reaches Linux's memory.
 */
#include <linux/capability.h>
#include <linux/cdev.h>
#include <linux/fs.h>
#include <linux/gfp.h>
#include <linux/io.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/sizes.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include "amithlon_abi.h"
#include "amithlon_pci_abi.h"
#include "memory_map.h"
#include "compat.h"

/* "auto" uses the reservations if the boot command line made them. */
static char *memory = "auto";
module_param(memory, charp, 0444);
MODULE_PARM_DESC(memory, "where Amiga memory comes from: reserved, allocated or auto");

static unsigned int pool_mb = 256;
module_param(pool_mb, uint, 0444);
MODULE_PARM_DESC(pool_mb, "size of the Amiga's fast memory pool in MiB when it is allocated");

/* A piece of the emulator's "physical memory" that is RAM: offsets
 * [start, end) are the pages from first_pfn on. */
struct ram_block {
	u64 start, end;
	unsigned long first_pfn;
	bool in_direct_map;	/* allocated from Linux, as opposed to reserved at boot */
};

static struct ram_block blocks[2];
static unsigned int block_count;
static bool allocated;
static struct amithlon_ram_layout layout;

/* What AMITHLON_GET_RANGE reports. */
struct amithlon_memory_range amithlon_ranges[AMITHLON_RANGE_CAPACITY];
unsigned int amithlon_range_count;

static struct cdev ram_cdev;
static const dev_t ram_dev = MKDEV(AMITHLON_MAJOR, AMITHLON_RAM_MINOR);

/* The page behind every part of the PCI window that is not a card. */
static struct page *spare_page;
/* The mappings of this device, for window_changed(). */
static struct address_space *ram_mapping;

static void report_range(u64 start, u64 end)
{
	amithlon_ranges[amithlon_range_count].first_page = (u32)(start >> PAGE_SHIFT);
	amithlon_ranges[amithlon_range_count].last_page = (u32)(end >> PAGE_SHIFT) - 1;
	amithlon_range_count++;
}

static const struct ram_block *block_of(u64 address, u64 size)
{
	unsigned int i;

	for (i = 0; i < block_count; i++)
		if (address >= blocks[i].start && address < blocks[i].end &&
		    size <= blocks[i].end - address)
			return &blocks[i];
	return NULL;
}

static int ram_open(struct inode *inode, struct file *file)
{
	if (!capable(CAP_SYS_RAWIO))
		return -EPERM;
	WRITE_ONCE(ram_mapping, file->f_mapping);
	return nonseekable_open(inode, file);
}

/* ptrace and /proc/<pid>/mem on memory allocated from Linux; the supervisor
 * reads system call arguments that lie in Amiga memory. (generic_access_phys
 * maps the page with ioremap, which refuses RAM that Linux owns.)
 */
static int ram_access(struct vm_area_struct *vma, unsigned long address, void *buffer,
		      int length, int write)
{
	u64 offset = ((u64)vma->vm_pgoff << PAGE_SHIFT) + (address - vma->vm_start);
	const struct ram_block *block;
	void *memory_at;

	if (address < vma->vm_start || length <= 0 || (u64)length > vma->vm_end - address)
		return -EINVAL;
	block = block_of(offset, (u64)length);
	if (!block)
		return -EINVAL;
	memory_at = phys_to_virt(PFN_PHYS(block->first_pfn) + (offset - block->start));
	if (write)
		memcpy(memory_at, buffer, (size_t)length);
	else
		memcpy(buffer, memory_at, (size_t)length);
	return length;
}

static const struct vm_operations_struct allocated_vm_ops = {
	.access = ram_access,
};

/* The same for memory that was reserved at boot, which Linux does not map. */
static const struct vm_operations_struct reserved_vm_ops = {
	.access = generic_access_phys,
};

/* --- the PCI window ---------------------------------------------------------- */

/* The page of a PCI card at this address, if a card that Linux does not
 * drive has a memory region there; otherwise the spare page.
 */
static unsigned long window_pfn(u64 address, bool *card)
{
	struct pci_dev *pdev = NULL;
	int number;

	for_each_pci_dev(pdev) {
		const struct device_driver *driver = READ_ONCE(pdev->dev.driver);

		if (driver && strcmp(driver->name, "amithlon_pci"))
			continue;
		for (number = 0; number < PCI_STD_NUM_BARS; number++) {
			const struct resource *region = pci_resource_n(pdev, number);

			if (!(region->flags & IORESOURCE_MEM) || (region->flags & IORESOURCE_UNSET) ||
			    !region->parent || address < region->start || address > region->end)
				continue;
			pci_dev_put(pdev);
			*card = true;
			return PHYS_PFN(address);
		}
	}
	*card = false;
	return page_to_pfn(spare_page);
}

static vm_fault_t window_fault(struct vm_fault *vmf)
{
	struct vm_area_struct *vma = vmf->vma;
	u64 address = ((u64)vma->vm_pgoff << PAGE_SHIFT) + (vmf->address - vma->vm_start);
	bool card;
	unsigned long pfn = window_pfn(address & PAGE_MASK, &card);

	return vmf_insert_pfn_prot(vma, vmf->address & PAGE_MASK, pfn,
				   card ? pgprot_noncached(vma->vm_page_prot) : vma->vm_page_prot);
}

static const struct vm_operations_struct window_vm_ops = {
	.fault = window_fault,
};

/* amithlon_pci has moved a card's memory: what the emulator has seen of
 * the window so far is forgotten and found again at the next access.
 */
static void window_changed(void)
{
	struct address_space *mapping = READ_ONCE(ram_mapping);

	if (mapping)
		unmap_mapping_range(mapping, AMITHLON_PCI_WINDOW_START,
				    AMITHLON_PCI_WINDOW_END - AMITHLON_PCI_WINDOW_START, 1);
}

static void (**window_hook)(void);

/* --- the device ---------------------------------------------------------------- */

static int ram_mmap_prepare(struct vm_area_desc *desc)
{
	u64 address = (u64)desc->pgoff << PAGE_SHIFT;
	u64 size = vma_desc_size(desc);
	const struct ram_block *block;

	if (address >> PAGE_SHIFT != desc->pgoff || !size)
		return -EINVAL;
	/* Shared mappings only. For a read-only file the mmap core clears
	 * VM_SHARED but keeps VM_MAYSHARE, so that is the flag to test.
	 */
	if (!vma_desc_test(desc, VMA_MAYSHARE_BIT))
		return -EINVAL;

	if (address >= AMITHLON_PCI_WINDOW_START) {
		if (address >= AMITHLON_PCI_WINDOW_END || size > AMITHLON_PCI_WINDOW_END - address)
			return -EINVAL;
		vma_desc_set_flags(desc, VMA_IO_BIT, VMA_PFNMAP_BIT, VMA_DONTEXPAND_BIT,
				   VMA_DONTDUMP_BIT);
		desc->vm_ops = &window_vm_ops;
		return 0;
	}

	block = block_of(address, size);
	if (!block)
		return -EINVAL;
	/* This is ordinary RAM: keep the normal cached page protection. */
	vma_desc_set_flags(desc, VMA_DONTEXPAND_BIT, VMA_DONTDUMP_BIT);
	desc->vm_ops = block->in_direct_map ? &allocated_vm_ops : &reserved_vm_ops;
	mmap_action_remap_full(desc, block->first_pfn + PHYS_PFN(address - block->start));
	return 0;
}

static long ram_ioctl(struct file *file, unsigned int command, unsigned long argument)
{
	if (command != AMITHLON_RAM_GET_LAYOUT)
		return -ENOTTY;
	return copy_to_user((void __user *)argument, &layout, sizeof(layout)) ? -EFAULT : 0;
}

static const struct file_operations ram_ops = {
	.owner = THIS_MODULE,
	.open = ram_open,
	.mmap_prepare = ram_mmap_prepare,
	.unlocked_ioctl = ram_ioctl,
	.compat_ioctl = compat_ptr_ioctl,
};

/* --- where the memory comes from ---------------------------------------------- */

static bool classic_ranges_reserved(void)
{
	return amithlon_range_is_reserved(AMITHLON_LOW_BANK_START, AMITHLON_LOW_BANK_END) &&
	       amithlon_range_is_reserved(AMITHLON_SLOW_START, AMITHLON_SLOW_END) &&
	       amithlon_range_is_reserved(AMITHLON_ROM_START, AMITHLON_ROM_END) &&
	       amithlon_range_is_reserved(AMITHLON_POOL_START, AMITHLON_POOL_END);
}

static void use_reserved(void)
{
	blocks[0] = (struct ram_block){ AMITHLON_LOW_BANK_START, AMITHLON_LOW_BANK_END,
					PHYS_PFN(AMITHLON_LOW_BANK_START), false };
	block_count = 1;
	layout.allocated = 0;
	layout.pool_start = AMITHLON_POOL_START;
	layout.pool_end = AMITHLON_POOL_END;
	pr_info("amithlon_compat: Amiga memory is what the boot command line reserved\n");
}

/* Can Linux give these pages away? They must all exist, lie in one zone and
 * not be memory the firmware or the kernel image occupies.
 */
static bool pages_could_be_taken(unsigned long first_pfn, unsigned long count)
{
	struct zone *zone = NULL;
	unsigned long pfn;

	for (pfn = first_pfn; pfn < first_pfn + count; pfn++) {
		struct page *page;

		if (!pfn_valid(pfn))
			return false;
		page = pfn_to_page(pfn);
		if (PageReserved(page) || (zone && page_zone(page) != zone))
			return false;
		zone = page_zone(page);
	}
	return true;
}

/* Takes the physical range [start, start + size) from Linux, moving away
 * whatever can be moved. Returns 0 on success.
 */
static int take_range(u64 start, u64 size)
{
	unsigned long first_pfn = PHYS_PFN(start), count = PHYS_PFN(size);

	if (!pages_could_be_taken(first_pfn, count))
		return -EBUSY;
	return alloc_contig_range(first_pfn, first_pfn + count, ACR_FLAGS_NONE,
				  GFP_KERNEL | __GFP_NOWARN);
}

/* Finds a place for a pool of this size: where the reserved pool is, if
 * that is free, so that the Amiga looks the same on every machine where it
 * can; otherwise the lowest place there is. Returns its address or 0.
 */
static u64 take_pool(u64 size)
{
	u64 start;

	if (size <= AMITHLON_POOL_HIGHEST - AMITHLON_POOL_START &&
	    !take_range(AMITHLON_POOL_START, size))
		return AMITHLON_POOL_START;
	for (start = AMITHLON_POOL_LOWEST; start + size <= AMITHLON_POOL_HIGHEST; start += SZ_16M)
		if (!take_range(start, size))
			return start;
	return 0;
}

static int use_allocated(void)
{
	u64 size = (u64)clamp(pool_mb, 32U, 1024U) * SZ_1M, pool = 0;
	struct page *fixed;

	/* A multiple of 16 MiB, and less if that much cannot be had in one piece. */
	for (size = round_down(size, SZ_16M); size >= SZ_32M; size = round_down(size / 2, SZ_16M)) {
		pool = take_pool(size);
		if (pool)
			break;
	}
	if (!pool) {
		pr_err("amithlon_compat: no 32 MiB of contiguous free memory between %#x and %#x for the Amiga\n",
		       AMITHLON_POOL_LOWEST, AMITHLON_POOL_HIGHEST);
		return -ENOMEM;
	}
	fixed = alloc_contig_pages(PHYS_PFN(AMITHLON_FIXED_END), GFP_KERNEL | __GFP_NOWARN,
				   numa_mem_id(), NULL);
	if (!fixed) {
		free_contig_range(PHYS_PFN(pool), PHYS_PFN(size));
		pr_err("amithlon_compat: no 16 MiB of contiguous free memory for the Amiga's low memory\n");
		return -ENOMEM;
	}
	/* Whatever was in these pages before is none of the Amiga's business. */
	memset(page_address(fixed), 0, AMITHLON_FIXED_END);
	memset(phys_to_virt(pool), 0, size);

	blocks[0] = (struct ram_block){ 0, AMITHLON_FIXED_END, page_to_pfn(fixed), true };
	blocks[1] = (struct ram_block){ pool, pool + size, PHYS_PFN(pool), true };
	block_count = 2;
	layout.allocated = 1;
	layout.pool_start = (u32)pool;
	layout.pool_end = (u32)(pool + size);
	pr_info("amithlon_compat: Amiga memory allocated from Linux: a pool of %llu MiB at its physical address %#llx, and the first 16 MiB at physical %#llx\n",
		size / SZ_1M, pool, (u64)PFN_PHYS(page_to_pfn(fixed)));
	if (size < (u64)pool_mb * SZ_1M)
		pr_warn("amithlon_compat: %u MiB were asked for; no larger contiguous block was free\n",
			pool_mb);
	return 0;
}

int amithlon_memory_init(void)
{
	bool reserved = classic_ranges_reserved();
	int rc;

	if (!strcmp(memory, "reserved") && !reserved) {
		pr_err("amithlon_compat: the classic memory ranges are not reserved; check the memmap= options\n");
		return -ENODEV;
	}
	if (strcmp(memory, "reserved") && strcmp(memory, "allocated") && strcmp(memory, "auto")) {
		pr_err("amithlon_compat: memory=%s is not reserved, allocated or auto\n", memory);
		return -EINVAL;
	}
	spare_page = alloc_page(GFP_KERNEL | __GFP_ZERO);
	if (!spare_page)
		return -ENOMEM;
	if (reserved && strcmp(memory, "allocated")) {
		use_reserved();
	} else {
		rc = use_allocated();
		if (rc)
			goto fail_page;
		allocated = true;
	}
	/* The same four ranges either way; only the pool moves. */
	report_range(AMITHLON_LOW_BANK_START, AMITHLON_LOW_BANK_END);
	report_range(AMITHLON_SLOW_START, AMITHLON_SLOW_END);
	report_range(AMITHLON_ROM_START, AMITHLON_ROM_END);
	report_range(layout.pool_start, layout.pool_end);

	rc = register_chrdev_region(ram_dev, 1, "amithlon_ram");
	if (rc)
		goto fail_memory;
	cdev_init(&ram_cdev, &ram_ops);
	ram_cdev.owner = THIS_MODULE;
	rc = cdev_add(&ram_cdev, ram_dev, 1);
	if (rc)
		goto fail_region;
	/* amithlon_pci, if it is loaded, says when it has moved a card. */
	window_hook = symbol_get(amithlon_pci_window_changed);
	if (window_hook)
		*window_hook = window_changed;
	return 0;

fail_region:
	unregister_chrdev_region(ram_dev, 1);
fail_memory:
	if (allocated) {
		free_contig_range(blocks[0].first_pfn, PHYS_PFN(AMITHLON_FIXED_END));
		free_contig_range(blocks[1].first_pfn, PHYS_PFN(blocks[1].end - blocks[1].start));
	}
fail_page:
	__free_page(spare_page);
	return rc;
}

void amithlon_memory_exit(void)
{
	if (window_hook) {
		*window_hook = NULL;
		symbol_put(amithlon_pci_window_changed);
	}
	cdev_del(&ram_cdev);
	unregister_chrdev_region(ram_dev, 1);
	if (allocated) {
		free_contig_range(blocks[0].first_pfn, PHYS_PFN(AMITHLON_FIXED_END));
		free_contig_range(blocks[1].first_pfn, PHYS_PFN(blocks[1].end - blocks[1].start));
	}
	__free_page(spare_page);
}
