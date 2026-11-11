// SPDX-License-Identifier: GPL-2.0-only
/* The release code of a card: register accesses that an Amiga driver
 * leaves behind with AMITHLON_PCI_REQUEST, to be carried out when the Amiga
 * is reset and the driver is gone without having switched its card off.
 * amithlon_pci_abi.h describes the format.
 *
 * The original copied the list without its end marker and ran it with
 * interrupts off, reading past the copy; it checked neither the region
 * number nor the offset. Here the list is bounded when it is taken, and
 * each access is checked against the card's region when it is made.
 */
#include <linux/compat.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/pci.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/unaligned.h>
#include "pci.h"

/* How many bytes the access is wide; 0 if the type byte ends the list. */
static unsigned int access_width(u8 type)
{
	switch (type & ~AMITHLON_PCI_CODE_LONG_OFFSET) {
	case 0xa0:
		return 1;
	case 0x90:
		return 2;
	case 0x80:
		return 4;
	}
	return 0;
}

static unsigned int header_size(u8 type)
{
	return (type & AMITHLON_PCI_CODE_LONG_OFFSET) ? 6 : 4;
}

static unsigned int entry_size(u8 type)
{
	return header_size(type) + (access_width(type) == 4 ? 4 : 2);
}

/* Takes a copy of the list at user_address, without its end marker. *code
 * is NULL afterwards if the list is empty.
 */
int release_code_copy(u32 user_address, u8 **code, unsigned int *size)
{
	const u8 __user *user = compat_ptr(user_address);
	unsigned int position = 0;
	u8 *buffer, head[3];

	*code = NULL;
	*size = 0;
	if (!user_address)
		return 0;
	buffer = kmalloc(AMITHLON_PCI_CODE_MAX, GFP_KERNEL);
	if (!buffer)
		return -ENOMEM;
	for (;;) {
		if (copy_from_user(head, user + position, sizeof(head))) {
			kfree(buffer);
			return -EFAULT;
		}
		if (!access_width(head[2]))
			break;
		if (position + entry_size(head[2]) > AMITHLON_PCI_CODE_MAX) {
			kfree(buffer);
			return -E2BIG;
		}
		if (copy_from_user(buffer + position, user + position, entry_size(head[2]))) {
			kfree(buffer);
			return -EFAULT;
		}
		/* The type byte decides the length: use the one that was checked. */
		buffer[position + 2] = head[2];
		position += entry_size(head[2]);
	}
	if (!position) {
		kfree(buffer);
		return 0;
	}
	*code = buffer;
	*size = position;
	return 0;
}

static void access_region(struct pci_dev *pdev, unsigned int number, unsigned int offset,
			  unsigned int width, bool write, u32 value)
{
	struct resource *region;
	void __iomem *memory;

	if (number >= PCI_STD_NUM_BARS)
		goto refuse;
	region = pci_resource_n(pdev, number);
	if ((region->flags & IORESOURCE_UNSET) || !resource_size(region) ||
	    offset + width > resource_size(region))
		goto refuse;
	if (amithlon_pci_trace)
		pci_info(pdev, "release code: %s region %u offset 0x%x, %u bytes, value 0x%x\n",
			 write ? "write" : "read", number, offset, width, value);
	if (region->flags & IORESOURCE_IO) {
		unsigned long port = region->start + offset;

		if (!write)
			(void)(width == 4 ? inl(port) : width == 2 ? inw(port) : inb(port));
		else if (width == 4)
			outl(value, port);
		else if (width == 2)
			outw((u16)value, port);
		else
			outb((u8)value, port);
		return;
	}
	if (!(region->flags & IORESOURCE_MEM))
		goto refuse;
	/* The emulator has the whole window mapped through /dev/mem, which
	 * records it as ordinary cached memory; a mapping of another kind is
	 * then refused, so ask for the same kind if the usual one fails.
	 */
	memory = ioremap(region->start + offset, width);
	if (!memory)
		memory = ioremap_cache(region->start + offset, width);
	if (!memory) {
		pci_warn(pdev, "release code: region %u could not be mapped\n", number);
		return;
	}
	if (!write)
		(void)(width == 4 ? readl(memory) : width == 2 ? readw(memory) : readb(memory));
	else if (width == 4)
		writel(value, memory);
	else if (width == 2)
		writew((u16)value, memory);
	else
		writeb((u8)value, memory);
	iounmap(memory);
	return;
refuse:
	pci_warn(pdev, "release code: no access to region %u at offset 0x%x\n", number, offset);
}

void release_code_run(struct amiga_card *card)
{
	unsigned int position = 0;

	while (position < card->release_size) {
		const u8 *entry = card->release_code + position;
		u8 operation = entry[1], type = entry[2];
		unsigned int width = access_width(type);
		const u8 *bytes = entry + header_size(type);
		unsigned int offset = (type & AMITHLON_PCI_CODE_LONG_OFFSET) ?
				      get_unaligned_be16(entry + 4) : entry[3];
		u32 value = width == 4 ? get_unaligned_be32(bytes) :
			    width == 2 ? get_unaligned_be16(bytes) : bytes[0];

		position += entry_size(type);
		switch (operation) {
		case AMITHLON_PCI_CODE_WRITE:
		case AMITHLON_PCI_CODE_READ:
			access_region(card->pdev, entry[0], offset, width,
				      operation == AMITHLON_PCI_CODE_WRITE, value);
			break;
		case AMITHLON_PCI_CODE_WAIT:
			/* The original wrote to port 0x80 that many times, about
			 * a microsecond each.
			 */
			fsleep(min(value, 1000000U));
			break;
		}
	}
}
