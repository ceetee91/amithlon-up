// SPDX-License-Identifier: GPL-2.0-only
/* amithlon_pci: PCI cards for AmigaOS drivers.
 *
 * Amithlon let an Amiga driver find a PCI card, read and write its
 * registers and take its interrupt, with Linux not involved in the card at
 * all. The emulator's part is small: it passes PCI commands to the kernel,
 * maps the address range that holds the cards' memory, and turns the
 * signal of a hardware interrupt into an Amiga interrupt. This module is
 * the kernel's part:
 *
 *   command.c       the PCI commands (find a card, configuration space,
 *                   regions, interrupt number). They arrive on /dev/irq31,
 *                   which amithlon_compat provides and passes on.
 *   bars.c          moves card memory to where the emulator maps it.
 *   irq.c           /dev/irqN for the interrupt lines of PCI cards.
 *   release_code.c  what an Amiga driver wants done to its card when the
 *                   Amiga is reset under it.
 *   main.c          which cards belong to the Amiga, and /dev/amipci, the
 *                   device the emulator uses to say "the Amiga was reset".
 *
 * A card belongs either to a Linux driver or to the Amiga, never to both.
 * It becomes the Amiga's when an Amiga driver first changes something on
 * it, provided no Linux driver has it; this module is then bound to it in
 * the place of a driver, which keeps Linux drivers away and shows in sysfs.
 * To keep a card from a Linux driver that would otherwise take it at boot,
 * load this module first and name the card:
 *
 *   claim=10ec:8029[,vendor:device...]
 *
 * The original is in drivers/char/irq.c and drivers/pci/pci.c of the
 * Amithlon kernel patch. Nothing of it is used here.
 */
#include <linux/capability.h>
#include <linux/cdev.h>
#include <linux/fs.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/slab.h>
#include "pci.h"

static char *claim;
module_param(claim, charp, 0444);
MODULE_PARM_DESC(claim, "cards to keep for the Amiga from the start: vendor:device[,...] in hexadecimal");
bool amithlon_pci_line_mode;
module_param_named(line_mode, amithlon_pci_line_mode, bool, 0444);
MODULE_PARM_DESC(line_mode, "switch a card's interrupt off at the interrupt controller even if the card can do it itself");
bool amithlon_pci_trace;
module_param_named(trace, amithlon_pci_trace, bool, 0644);
MODULE_PARM_DESC(trace, "log every PCI command");

DEFINE_MUTEX(amithlon_pci_mutex);
LIST_HEAD(amithlon_pci_cards);
DEFINE_SPINLOCK(amithlon_pci_cards_lock);

static struct pci_driver stub;

/* The card's record if it is the Amiga's. Hold the device lock, or be the
 * probe or remove function.
 */
struct amiga_card *card_of(struct pci_dev *pdev)
{
	return pdev->dev.driver == &stub.driver ? pci_get_drvdata(pdev) : NULL;
}

/* Called by the driver core when card_claim binds this module to a card. */
static int stub_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
	struct amiga_card *card;
	unsigned long flags;
	int rc;

	card = kzalloc(sizeof(*card), GFP_KERNEL);
	if (!card)
		return -ENOMEM;
	card->pdev = pdev;
	bars_move_into_window(pdev);
	/* Makes the card answer at its regions and routes its interrupt. */
	rc = pci_enable_device(pdev);
	if (rc) {
		kfree(card);
		return rc;
	}
	card->maskable = pci_intx_mask_supported(pdev) && !amithlon_pci_line_mode;
	pci_set_drvdata(pdev, card);
	spin_lock_irqsave(&amithlon_pci_cards_lock, flags);
	/* Its interrupt stays off until an Amiga task asks for the line. */
	if (card->maskable)
		pci_intx(pdev, 0);
	list_add_tail(&card->link, &amithlon_pci_cards);
	spin_unlock_irqrestore(&amithlon_pci_cards_lock, flags);
	irq_cards_changed();
	pci_info(pdev, "[%04x:%04x] is the Amiga's now, interrupt %u%s\n", pdev->vendor,
		 pdev->device, pdev->irq,
		 card->maskable ? "" : " (cannot be switched off at the card)");
	return 0;
}

/* Called when the card is given back, and if it is unplugged. */
static void stub_remove(struct pci_dev *pdev)
{
	struct amiga_card *card = pci_get_drvdata(pdev);
	unsigned long flags;

	spin_lock_irqsave(&amithlon_pci_cards_lock, flags);
	list_del(&card->link);
	/* Nobody will answer the card's interrupt from here on. It is left
	 * switched off if it is asking for attention right now.
	 */
	if (card->maskable) {
		pci_intx(pdev, 0);
		pci_check_and_unmask_intx(pdev);
	}
	spin_unlock_irqrestore(&amithlon_pci_cards_lock, flags);
	irq_cards_changed();
	if (card->requested)
		pci_release_selected_regions(pdev, card->io_regions);
	pci_disable_device(pdev);	/* also stops it from starting transfers */
	kfree(card->release_code);
	kfree(card);
	pci_info(pdev, "given back by the Amiga\n");
}

static const struct pci_device_id no_ids[] = { { } };

static struct pci_driver stub = {
	.name = KBUILD_MODNAME,
	.id_table = no_ids,	/* bound only by card_claim, through driver_override */
	.probe = stub_probe,
	.remove = stub_remove,
};

/* Makes the card the Amiga's. Returns 0 if it is afterwards, -EBUSY if a
 * Linux driver has it. Called with amithlon_pci_mutex held and the device
 * lock not held.
 */
int card_claim(struct pci_dev *pdev, bool reserved)
{
	struct amiga_card *card;
	int rc = 0;

	device_lock(&pdev->dev);
	if (pdev->dev.driver && pdev->dev.driver != &stub.driver)
		rc = -EBUSY;
	else if (!pdev->dev.driver)
		rc = 1;
	device_unlock(&pdev->dev);
	if (rc <= 0)
		return rc;
	rc = device_set_driver_override(&pdev->dev, KBUILD_MODNAME);
	if (rc)
		return rc;
	rc = device_driver_attach(&stub.driver, &pdev->dev);
	if (rc) {
		device_set_driver_override(&pdev->dev, NULL);
		return rc;
	}
	device_lock(&pdev->dev);
	card = card_of(pdev);
	if (card)
		card->reserved = reserved;
	device_unlock(&pdev->dev);
	return card ? 0 : -ENODEV;
}

/* Gives a card back, unless it was reserved with claim=; in that case only
 * what an Amiga driver registered is forgotten. Called with
 * amithlon_pci_mutex held.
 */
static void card_give_back(struct pci_dev *pdev, bool run_release_code)
{
	struct amiga_card *card;
	bool unbind = false;

	device_lock(&pdev->dev);
	card = card_of(pdev);
	if (card) {
		if (run_release_code && card->release_code) {
			pci_info(pdev, "running the release code of \"%s\"\n", card->name);
			release_code_run(card);
		}
		if (run_release_code)
			pci_clear_master(pdev);
		if (card->requested) {
			pci_release_selected_regions(pdev, card->io_regions);
			card->requested = false;
		}
		kfree(card->release_code);
		card->release_code = NULL;
		card->release_size = 0;
		unbind = !card->reserved;
	}
	device_unlock(&pdev->dev);
	if (unbind) {
		device_release_driver(&pdev->dev);
		device_set_driver_override(&pdev->dev, NULL);
	}
}

/* AMITHLON_PCI_RELEASE: the Amiga driver lets go of the card in an orderly
 * way, so its release code is not wanted.
 */
void card_release(struct pci_dev *pdev)
{
	card_give_back(pdev, false);
}

/* The Amiga was reset: its drivers are gone. Every card is silenced with
 * the release code its driver left, stopped from starting transfers, and
 * given back.
 */
void cards_reset(void)
{
	struct pci_dev *pdev = NULL;

	mutex_lock(&amithlon_pci_mutex);
	for_each_pci_dev(pdev)
		card_give_back(pdev, true);
	mutex_unlock(&amithlon_pci_mutex);
}

/* An Amiga task asks for interrupt line "irq". A driver that only reads
 * the configuration of its card and then uses ports and interrupt has not
 * taken the card yet; take every card on the line that has no Linux driver.
 */
void cards_claim_line(unsigned int irq)
{
	struct pci_dev *pdev = NULL;

	mutex_lock(&amithlon_pci_mutex);
	for_each_pci_dev(pdev)
		if (pdev->irq == irq && pdev->hdr_type == PCI_HEADER_TYPE_NORMAL &&
		    !pci_domain_nr(pdev->bus))
			(void)card_claim(pdev, false);
	mutex_unlock(&amithlon_pci_mutex);
}

/* The cards named by claim=. */
static void claim_reserved(void)
{
	const char *text = claim;
	unsigned int vendor, device;
	struct pci_dev *pdev;
	int length, found;

	while (text && *text) {
		length = 0;
		if (sscanf(text, "%x:%x%n", &vendor, &device, &length) < 2 || !length) {
			pr_warn("amithlon_pci: claim=%s: expected vendor:device[,...]\n", claim);
			return;
		}
		found = 0;
		pdev = NULL;
		mutex_lock(&amithlon_pci_mutex);
		while ((pdev = pci_get_device(vendor, device, pdev))) {
			int rc = card_claim(pdev, true);

			found++;
			if (rc)
				pci_warn(pdev, "could not be kept for the Amiga (error %d)\n", -rc);
		}
		mutex_unlock(&amithlon_pci_mutex);
		if (!found)
			pr_info("amithlon_pci: claim: no card %04x:%04x\n", vendor, device);
		text += length;
		if (*text == ',')
			text++;
	}
}

/* --- /dev/amipci -------------------------------------------------------- */

static struct cdev reset_device;
static const dev_t reset_number = MKDEV(AMITHLON_MAJOR, AMITHLON_PCI_MINOR);

static int reset_open(struct inode *inode, struct file *file)
{
	if (!capable(CAP_SYS_RAWIO))
		return -EPERM;
	return nonseekable_open(inode, file);
}

/* Any ioctl, and closing the device, means the same thing. */
static long reset_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	cards_reset();
	return 0;
}

static int reset_release(struct inode *inode, struct file *file)
{
	cards_reset();
	return 0;
}

static const struct file_operations reset_ops = {
	.owner = THIS_MODULE,
	.open = reset_open,
	.release = reset_release,
	.unlocked_ioctl = reset_ioctl,
	.compat_ioctl = reset_ioctl,
};

/* For amithlon_compat, which owns /dev/irq31. */
long amithlon_pci_op(void __user *argument)
{
	return pci_command(argument);
}
EXPORT_SYMBOL_GPL(amithlon_pci_op);

void (*amithlon_pci_window_changed)(void);
EXPORT_SYMBOL_GPL(amithlon_pci_window_changed);

static int __init amithlon_pci_init(void)
{
	int rc;

	static_assert(sizeof(struct amithlon_pci_op) == 92);
	static_assert(offsetof(struct amithlon_pci_op, handle) == 60);
	static_assert(AMITHLON_PCI_OP == 0xc05c6910U);

	rc = pci_register_driver(&stub);
	if (rc)
		return rc;
	rc = irq_lines_init();
	if (rc)
		goto fail_driver;
	rc = register_chrdev_region(reset_number, 1, "amithlon_pci");
	if (rc)
		goto fail_lines;
	cdev_init(&reset_device, &reset_ops);
	reset_device.owner = THIS_MODULE;
	rc = cdev_add(&reset_device, reset_number, 1);
	if (rc)
		goto fail_region;
	claim_reserved();
	pr_info("amithlon_pci: PCI commands, /dev/amipci and the interrupt lines of PCI cards ready\n");
	return 0;

fail_region:
	unregister_chrdev_region(reset_number, 1);
fail_lines:
	irq_lines_exit();
fail_driver:
	pci_unregister_driver(&stub);
	return rc;
}

static void __exit amithlon_pci_exit(void)
{
	cdev_del(&reset_device);
	unregister_chrdev_region(reset_number, 1);
	irq_lines_exit();
	pci_unregister_driver(&stub);	/* gives every card back */
}

module_init(amithlon_pci_init);
module_exit(amithlon_pci_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Amithlon kernel interface: PCI cards for AmigaOS drivers");
