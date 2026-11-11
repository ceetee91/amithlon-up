// SPDX-License-Identifier: GPL-2.0-only
/* AMITHLON_PCI_OP: the PCI commands of the emulator (amithlon_pci_abi.h).
 *
 * The original is pcicommand() in drivers/char/irq.c of the Amithlon
 * kernel patch. It handed the address of the kernel's struct pci_dev to
 * the emulator as the handle and used whatever came back as a pointer.
 * Here a handle is a number made of the card's bus, slot and function, and
 * each command looks the card up again.
 *
 * Anyone may look: searching, reading configuration space and asking for
 * regions, interrupt and name work on every card. Changing a card means
 * taking it (card_claim), which fails if a Linux driver has it; the command
 * then reports failure and changes nothing.
 */
#include <linux/compat.h>
#include <linux/pci.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include "pci.h"

#define HANDLE_TAG 0x50430000U	/* in the upper half of every handle */

static u32 handle_of(struct pci_dev *pdev)
{
	return HANDLE_TAG | (u32)pdev->bus->number << 8 | pdev->devfn;
}

/* The card a handle stands for, with a reference, or NULL. */
static struct pci_dev *card_by_handle(u32 handle)
{
	if ((handle & 0xffff0000U) != HANDLE_TAG)
		return NULL;
	return pci_get_domain_bus_and_slot(0, (handle >> 8) & 0xff, handle & 0xff);
}

/* The three searches that continue after the card of start_handle. Only
 * PCI domain 0 is shown: a handle has no room for more, and neither had
 * the kernel this interface comes from.
 */
static u32 find_next(const struct amithlon_pci_op *op)
{
	struct pci_dev *pdev = NULL;
	u32 handle;

	if (op->start_handle) {
		pdev = card_by_handle(op->start_handle);
		if (!pdev)
			return 0;
	}
	do {
		if (op->command == AMITHLON_PCI_FIND_DEVICE)
			pdev = pci_get_device(op->vendor_id, op->device_id, pdev);
		else if (op->command == AMITHLON_PCI_FIND_SUBSYS)
			pdev = pci_get_subsys(op->vendor_id, op->device_id,
					      op->subsystem_vendor_id, op->subsystem_device_id, pdev);
		else
			pdev = pci_get_class(op->class_code, pdev);
	} while (pdev && pci_domain_nr(pdev->bus));
	handle = pdev ? handle_of(pdev) : 0;
	pci_dev_put(pdev);
	return handle;
}

static int access_size(int command)
{
	switch (command) {
	case AMITHLON_PCI_READ_BYTE:
	case AMITHLON_PCI_WRITE_BYTE:
		return 1;
	case AMITHLON_PCI_READ_WORD:
	case AMITHLON_PCI_WRITE_WORD:
		return 2;
	}
	return 4;
}

/* The "interrupt disable" bit of the command register belongs to irq.c,
 * which switches the card's interrupt off with it until the Amiga has dealt
 * with the card. If the access covers that bit, returns how far to shift
 * the accessed value to find it; otherwise -1.
 */
static int interrupt_bit_shift(const struct amiga_card *card, int offset, int size)
{
	if (!card || !card->maskable || offset > PCI_COMMAND + 1 || offset + size <= PCI_COMMAND + 1)
		return -1;
	return 8 * (PCI_COMMAND + 1 - offset) + 2;	/* bit 10 of the register */
}

static void read_config(struct pci_dev *pdev, struct amithlon_pci_op *op)
{
	int size = access_size(op->command), shift;
	u8 byte = 0;
	u16 word = 0;
	u32 value = 0;

	op->config_data = 0;
	if (op->offset < 0 || op->offset + size > pdev->cfg_size) {
		op->result = PCIBIOS_BAD_REGISTER_NUMBER;
		return;
	}
	if (size == 1) {
		op->result = pci_read_config_byte(pdev, op->offset, &byte);
		value = byte;
	} else if (size == 2) {
		op->result = pci_read_config_word(pdev, op->offset, &word);
		value = word;
	} else {
		op->result = pci_read_config_dword(pdev, op->offset, &value);
	}
	/* The Amiga driver did not set the bit and does not see it. */
	device_lock(&pdev->dev);
	shift = interrupt_bit_shift(card_of(pdev), op->offset, size);
	device_unlock(&pdev->dev);
	if (shift >= 0)
		value &= ~(1U << shift);
	op->config_data = value;
}

static void write_config(struct pci_dev *pdev, struct amithlon_pci_op *op)
{
	int size = access_size(op->command), shift;
	u32 value = op->config_data;
	unsigned long flags;
	u16 command;

	if (op->offset < 0 || op->offset + size > pdev->cfg_size) {
		op->result = PCIBIOS_BAD_REGISTER_NUMBER;
		return;
	}
	if (card_claim(pdev, false)) {
		dev_info_once(&pdev->dev, "a Linux driver has this card: the Amiga's configuration writes are ignored\n");
		op->result = PCIBIOS_SET_FAILED;
		return;
	}
	device_lock(&pdev->dev);
	shift = interrupt_bit_shift(card_of(pdev), op->offset, size);
	/* Reading the bit and writing it back must not be separated by the
	 * interrupt handler changing it.
	 */
	spin_lock_irqsave(&amithlon_pci_cards_lock, flags);
	if (shift >= 0) {
		pci_read_config_word(pdev, PCI_COMMAND, &command);
		value &= ~(1U << shift);
		if (command & PCI_COMMAND_INTX_DISABLE)
			value |= 1U << shift;
	}
	if (size == 1)
		op->result = pci_write_config_byte(pdev, op->offset, (u8)value);
	else if (size == 2)
		op->result = pci_write_config_word(pdev, op->offset, (u16)value);
	else
		op->result = pci_write_config_dword(pdev, op->offset, value);
	spin_unlock_irqrestore(&amithlon_pci_cards_lock, flags);
	device_unlock(&pdev->dev);
}

/* AMITHLON_PCI_GET_BASE. A region that is not there, or lies above 4 GiB,
 * is reported as all zeroes, which is how an unused base address register
 * looked in the original.
 */
static void get_base(struct pci_dev *pdev, struct amithlon_pci_op *op)
{
	struct resource *region;

	op->start = op->end = op->flags = 0;
	if (op->base_number < 0 || op->base_number >= PCI_STD_NUM_BARS)
		return;
	region = pci_resource_n(pdev, op->base_number);
	if (!(region->flags & (IORESOURCE_IO | IORESOURCE_MEM)) ||
	    (region->flags & IORESOURCE_UNSET) || region->end > U32_MAX)
		return;
	op->start = (u32)region->start;
	op->end = (u32)region->end;
	op->flags = (u32)region->flags & AMITHLON_PCI_BASE_REGISTER_BITS;
	if (region->flags & IORESOURCE_IO)
		op->flags |= AMITHLON_PCI_BASE_IO;
	if (region->flags & IORESOURCE_MEM)
		op->flags |= AMITHLON_PCI_BASE_MEMORY;
	if (region->flags & IORESOURCE_PREFETCH)
		op->flags |= AMITHLON_PCI_BASE_PREFETCH;
}

/* AMITHLON_PCI_REQUEST: an Amiga driver takes the card and leaves its name
 * and, if it wants, release code. The original reserved all regions of the
 * card under that name. Here the I/O port regions are; the memory regions
 * are not, because a modern kernel takes a reserved memory region out of
 * every /dev/mem mapping, and that mapping is how the Amiga reaches it.
 */
static int request_card(struct pci_dev *pdev, const struct amithlon_pci_op *op)
{
	struct amiga_card *card;
	unsigned int size;
	char name[sizeof(card->name)] = "amithlon pci system";
	long length;
	u8 *code;
	int rc;

	if (op->name) {
		length = strncpy_from_user(name, compat_ptr(op->name), sizeof(name));
		if (length < 0)
			return -EFAULT;
		name[sizeof(name) - 1] = 0;
	}
	rc = release_code_copy(op->release_code, &code, &size);
	if (rc)
		return rc;
	rc = card_claim(pdev, false);
	if (rc) {
		kfree(code);
		return rc;
	}
	device_lock(&pdev->dev);
	card = card_of(pdev);
	if (!card)
		rc = -ENODEV;
	else if (card->requested)
		rc = -EBUSY;
	if (!rc) {
		strscpy(card->name, name, sizeof(card->name));
		card->io_regions = pci_select_bars(pdev, IORESOURCE_IO);
		rc = pci_request_selected_regions(pdev, card->io_regions, card->name);
	}
	if (!rc) {
		card->requested = true;
		card->release_code = code;
		card->release_size = size;
		code = NULL;
		pci_info(pdev, "taken by the Amiga driver \"%s\"%s\n", card->name,
			 card->release_code ? ", which left release code" : "");
	}
	device_unlock(&pdev->dev);
	kfree(code);
	return rc;
}

/* Everything that acts on one card. */
static long card_command(struct pci_dev *pdev, struct amithlon_pci_op *op)
{
	char name[32];

	switch (op->command) {
	case AMITHLON_PCI_FIND_CAPABILITY:
		op->capability_offset = pci_find_capability(pdev, op->capability);
		return 0;
	case AMITHLON_PCI_SET_POWER:
		if (op->power_state < PCI_D0 || op->power_state > PCI_D3hot)
			op->old_power_state = -EINVAL;
		else
			op->old_power_state = card_claim(pdev, false) ?:
				pci_set_power_state(pdev, (pci_power_t)op->power_state);
		return 0;
	case AMITHLON_PCI_ENABLE:
		/* Taking the card switches it on and routes its interrupt. */
		op->result = card_claim(pdev, false);
		return 0;
	case AMITHLON_PCI_DISABLE:
		/* As in Linux 2.4: the card may no longer start transfers. */
		device_lock(&pdev->dev);
		if (card_of(pdev))
			pci_clear_master(pdev);
		device_unlock(&pdev->dev);
		return 0;
	case AMITHLON_PCI_RELEASE:
		card_release(pdev);
		return 0;
	case AMITHLON_PCI_REQUEST:
		op->result = request_card(pdev, op);
		return 0;
	case AMITHLON_PCI_READ_BYTE:
	case AMITHLON_PCI_READ_WORD:
	case AMITHLON_PCI_READ_LONG:
		read_config(pdev, op);
		return 0;
	case AMITHLON_PCI_WRITE_BYTE:
	case AMITHLON_PCI_WRITE_WORD:
	case AMITHLON_PCI_WRITE_LONG:
		write_config(pdev, op);
		return 0;
	case AMITHLON_PCI_GET_BASE:
		get_base(pdev, op);
		return 0;
	case AMITHLON_PCI_GET_INFO:
		op->bus = pdev->bus->number;
		op->device = PCI_SLOT(pdev->devfn);
		op->function = PCI_FUNC(pdev->devfn);
		op->irq = pdev->irq;
		return 0;
	case AMITHLON_PCI_GET_NAME:
		/* Linux 2.4 had a table of card names and fell back to this
		 * text for a card it did not know. There is no such table now.
		 */
		scnprintf(name, sizeof(name), "PCI device %04x:%04x", pdev->vendor, pdev->device);
		return copy_to_user(compat_ptr(op->name), name, strlen(name) + 1) ? -EFAULT : 0;
	}
	return -EINVAL;
}

static long dispatch(struct amithlon_pci_op *op)
{
	struct pci_dev *pdev;
	long rc;

	switch (op->command) {
	case AMITHLON_PCI_FIND_SLOT:
		pdev = pci_get_domain_bus_and_slot(0, op->bus, PCI_DEVFN(op->device, op->function));
		op->handle = pdev ? handle_of(pdev) : 0;
		pci_dev_put(pdev);
		return 0;
	case AMITHLON_PCI_FIND_SUBSYS:
	case AMITHLON_PCI_FIND_DEVICE:
	case AMITHLON_PCI_FIND_CLASS:
		op->handle = find_next(op);
		return 0;
	case AMITHLON_PCI_FIND_CAPABILITY ... AMITHLON_PCI_REQUEST:
	case AMITHLON_PCI_READ_BYTE ... AMITHLON_PCI_WRITE_LONG:
	case AMITHLON_PCI_GET_BASE ... AMITHLON_PCI_GET_NAME:
		break;
	default:
		return -EINVAL;
	}
	pdev = card_by_handle(op->start_handle);
	if (!pdev) {
		/* The original followed the handle as a pointer. Answer like
		 * a card that is not there.
		 */
		op->capability_offset = 0;
		op->old_power_state = op->result = -ENODEV;
		op->config_data = op->start = op->end = op->flags = op->irq = 0;
		return 0;
	}
	rc = card_command(pdev, op);
	pci_dev_put(pdev);
	return rc;
}

long pci_command(void __user *argument)
{
	static bool prepared;
	struct amithlon_pci_op op;
	long rc;

	if (copy_from_user(&op, argument, sizeof(op)))
		return -EFAULT;
	mutex_lock(&amithlon_pci_mutex);
	if (!prepared) {
		bars_prepare_free_devices();
		prepared = true;
	}
	rc = dispatch(&op);
	if (amithlon_pci_trace)
		pr_info("amithlon_pci: command %d on %08x, offset 0x%x: rc %ld, handle %08x, result %d, data 0x%x\n",
			op.command, op.start_handle, op.offset, rc, op.handle, op.result,
			op.config_data);
	mutex_unlock(&amithlon_pci_mutex);
	if (!rc && copy_to_user(argument, &op, sizeof(op)))
		rc = -EFAULT;
	return rc;
}
