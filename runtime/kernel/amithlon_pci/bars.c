// SPDX-License-Identifier: GPL-2.0-only
/* Where a card's memory is.
 *
 * An Amiga driver uses a card's memory by its physical address: the
 * emulator maps all of AMITHLON_PCI_WINDOW at start, at the same addresses
 * (from /dev/mem as far as it knows; from /dev/amithlon_ram in fact, see
 * amithlon_compat/memory.c), and in a 32-bit process nothing above 3 GiB
 * can be mapped at its own address at all. The firmware of a PC puts card memory just
 * below 4 GiB. The original kernel therefore moved the memory of every card
 * into the window while it booted (pci_fixup_uae in drivers/pci/pci.c of
 * the patch). Here only the cards that no Linux driver has are moved: a
 * Linux driver neither needs it nor could it map its card afterwards, the
 * emulator's mapping being in the way.
 *
 * The cards go into the upper part of the window, from
 * AMITHLON_PCI_CARDS_START; amithlon_pci_abi.h says why.
 *
 * Only memory regions are moved. I/O port regions stay where they are; the
 * emulator reaches ports with iopl().
 */
#include <linux/ioport.h>
#include <linux/pci.h>
#include "pci.h"

static bool in_window(const struct resource *region)
{
	return region->start >= AMITHLON_PCI_CARDS_START &&
	       region->end < AMITHLON_PCI_WINDOW_END;
}

/* Writes the address of a region into the card's base address register.
 * The card must not answer at a half-written address, so it is taken off
 * the bus for the moment.
 */
static void write_base_register(struct pci_dev *pdev, int number)
{
	struct resource *region = pci_resource_n(pdev, number);
	int reg = PCI_BASE_ADDRESS_0 + 4 * number;
	struct pci_bus_region address;
	u16 command;

	pcibios_resource_to_bus(pdev->bus, &address, region);
	pci_read_config_word(pdev, PCI_COMMAND, &command);
	pci_write_config_word(pdev, PCI_COMMAND, command & ~PCI_COMMAND_MEMORY);
	pci_write_config_dword(pdev, reg, lower_32_bits(address.start) |
			       (region->flags & PCI_REGION_FLAG_MASK));
	if (region->flags & IORESOURCE_MEM_64)
		pci_write_config_dword(pdev, reg + 4, upper_32_bits(address.start));
	pci_write_config_word(pdev, PCI_COMMAND, command);
}

/* Moves every memory region of the card that lies outside the window into
 * it. The caller makes sure no driver is using the card. A region that
 * cannot be moved (no room, or the card is behind a bridge whose own range
 * lies elsewhere) stays where it is, and the Amiga cannot reach it.
 */
void bars_move_into_window(struct pci_dev *pdev)
{
	void (*changed)(void);
	bool moved = false;
	int number;

	for (number = 0; number < PCI_STD_NUM_BARS; number++) {
		struct resource *region = pci_resource_n(pdev, number);
		struct resource *bus = region->parent;
		resource_size_t old_start = region->start, old_end = region->end;
		resource_size_t size = resource_size(region);

		if (!(region->flags & IORESOURCE_MEM) || (region->flags & IORESOURCE_UNSET) ||
		    !bus || in_window(region))
			continue;
		release_resource(region);
		if (allocate_resource(bus, region, size,
				      max_t(resource_size_t, bus->start, AMITHLON_PCI_CARDS_START),
				      min_t(resource_size_t, bus->end, AMITHLON_PCI_WINDOW_END - 1),
				      size, NULL, NULL)) {
			region->start = old_start;
			region->end = old_end;
			if (request_resource(bus, region))
				pci_err(pdev, "memory region %d could not be put back at %pa\n",
					number, &old_start);
			pci_warn(pdev, "memory region %d stays at %pa, where the Amiga cannot reach it\n",
				 number, &old_start);
			continue;
		}
		write_base_register(pdev, number);
		pci_info(pdev, "memory region %d moved from %pa to %pa for the Amiga\n",
			 number, &old_start, &region->start);
		moved = true;
	}
	/* The emulator may have looked at these addresses before. */
	changed = READ_ONCE(amithlon_pci_window_changed);
	if (moved && changed)
		changed();
}

/* Run once, when the emulator sends its first PCI command; every Linux
 * driver of this system has been loaded by then. Moves the memory of all
 * cards that were left without a driver and finds out their interrupt
 * lines, so that what an Amiga program is shown about a card stays the same
 * when it later takes it.
 */
void bars_prepare_free_devices(void)
{
	struct pci_dev *pdev = NULL;

	for_each_pci_dev(pdev) {
		if (pdev->hdr_type != PCI_HEADER_TYPE_NORMAL)
			continue;
		device_lock(&pdev->dev);
		if (!pdev->dev.driver) {
			bars_move_into_window(pdev);
			/* Until a card is switched on for the first time, the
			 * kernel only knows the interrupt number the firmware
			 * wrote into it, which with an I/O APIC need not be the
			 * line the interrupt arrives on. Switching it on and off
			 * again leaves the real number in pdev->irq.
			 */
			if (pdev->pin && !pci_enable_device(pdev))
				pci_disable_device(pdev);
		}
		device_unlock(&pdev->dev);
	}
}
