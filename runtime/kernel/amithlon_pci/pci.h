/* SPDX-License-Identifier: GPL-2.0-only */
/* What the source files of amithlon_pci share. */
#ifndef AMITHLON_PCI_H
#define AMITHLON_PCI_H

#include <linux/list.h>
#include <linux/mutex.h>
#include <linux/pci.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include "amithlon_abi.h"
#include "amithlon_pci_abi.h"

/* A PCI function that is left to the Amiga: no Linux driver has it, and
 * this module is bound to it in a driver's place. It is the driver data of
 * the device while that lasts.
 */
struct amiga_card {
	struct list_head link;		/* in cards */
	struct pci_dev *pdev;
	bool reserved;			/* named in claim=: stays ours when the Amiga is reset */
	bool maskable;			/* its interrupt can be switched off at the card */
	bool requested;			/* an Amiga driver said AMITHLON_PCI_REQUEST */
	char name[48];			/* the name that driver gave */
	int io_regions;			/* I/O port regions held under that name, as a bit mask */
	u8 *release_code;		/* what to do to the card when the Amiga is reset */
	unsigned int release_size;
};

/* main.c */
extern struct mutex amithlon_pci_mutex;	/* serialises the commands, claiming and the reset */
extern struct list_head amithlon_pci_cards;
extern spinlock_t amithlon_pci_cards_lock;	/* the list; taken in the interrupt handler */
extern bool amithlon_pci_line_mode;
extern bool amithlon_pci_trace;
int card_claim(struct pci_dev *pdev, bool reserved);
struct amiga_card *card_of(struct pci_dev *pdev);
void card_release(struct pci_dev *pdev);
void cards_claim_line(unsigned int irq);
void cards_reset(void);

/* command.c */
long pci_command(void __user *argument);

/* bars.c */
void bars_move_into_window(struct pci_dev *pdev);
void bars_prepare_free_devices(void);

/* release_code.c */
int release_code_copy(u32 user_address, u8 **code, unsigned int *size);
void release_code_run(struct amiga_card *card);

/* irq.c */
int irq_lines_init(void);
void irq_lines_exit(void);
void irq_cards_changed(void);

#endif
