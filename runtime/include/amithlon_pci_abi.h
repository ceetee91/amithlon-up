/* SPDX-License-Identifier: GPL-2.0-only */
/* The PCI part of the interface between the emulator and its kernel, as
 * the original patched Linux 2.4 kernel offered it (drivers/char/irq.c and
 * amithlon_pci.h in the published patch). One ioctl carries every PCI
 * operation; the emulator sends it on /dev/irq31. A second device,
 * /dev/amipci, exists only to be told "the Amiga was reset": any ioctl on
 * it, and closing it, gives every card back.
 *
 * The emulator is a 32-bit program, so the structure has the i386 layout.
 * docs/AMITHLON_ABI.md describes the original; section 3.8 of
 * docs/ARCHITECTURE.md says where this implementation differs.
 */
#ifndef AMITHLON_PCI_ABI_H
#define AMITHLON_PCI_ABI_H

#include <linux/ioctl.h>
#include <linux/types.h>

#define AMITHLON_PCI_MINOR 255		/* /dev/amipci, major AMITHLON_MAJOR */

#define AMITHLON_PCI_FIND_SLOT 1	/* bus, device, function -> handle */
#define AMITHLON_PCI_FIND_SUBSYS 2	/* ids, start_handle -> handle */
#define AMITHLON_PCI_FIND_DEVICE 3	/* vendor, device, start_handle -> handle */
#define AMITHLON_PCI_FIND_CLASS 4	/* class_code, start_handle -> handle */
#define AMITHLON_PCI_FIND_CAPABILITY 5	/* capability -> capability_offset */
#define AMITHLON_PCI_SET_POWER 6	/* power_state -> old_power_state */
#define AMITHLON_PCI_ENABLE 7		/* -> result */
#define AMITHLON_PCI_DISABLE 8
#define AMITHLON_PCI_RELEASE 9		/* forget a REQUEST without running its release code */
#define AMITHLON_PCI_REQUEST 10		/* name, release_code -> result */
#define AMITHLON_PCI_READ_BYTE 20	/* offset -> config_data, result */
#define AMITHLON_PCI_READ_WORD 21
#define AMITHLON_PCI_READ_LONG 22
#define AMITHLON_PCI_WRITE_BYTE 23	/* offset, config_data -> result */
#define AMITHLON_PCI_WRITE_WORD 24
#define AMITHLON_PCI_WRITE_LONG 25
#define AMITHLON_PCI_GET_BASE 30	/* base_number -> start, end, flags */
#define AMITHLON_PCI_GET_INFO 31	/* -> bus, device, function, irq */
#define AMITHLON_PCI_GET_NAME 32	/* -> text at name */

/* "pcidata" in the original. Every operation but the first four acts on
 * the card named by start_handle; the FIND operations continue the search
 * after it, or start at the beginning if it is 0. A handle of 0 coming back
 * means "no (more) such card".
 */
struct amithlon_pci_op {
	__s32 command;

	/* in */
	__u8 bus, device, function;
	__u8 pad;
	__u32 vendor_id, device_id;
	__u32 subsystem_vendor_id, subsystem_device_id;
	__u32 class_code;
	__u32 start_handle;
	__s32 capability;
	__s32 power_state;
	__s32 base_number;
	__s32 offset;
	__u32 name;		/* user pointer to text */
	__u32 release_code;	/* user pointer to the release code, see below */

	/* out */
	__s32 capability_offset;
	__u32 handle;
	__s32 old_power_state;
	__s32 result;
	__u32 config_data;
	__u32 start, end;	/* of a base address region; end is the last byte */
	__u32 flags;
	__u32 irq;
};
#define AMITHLON_PCI_OP _IOWR('i', 16, struct amithlon_pci_op)

/* The flags of AMITHLON_PCI_GET_BASE, as Linux 2.4 had them. The low four
 * bits are the low bits of the base address register itself, which is what
 * the published test program looks at (bit 0: I/O ports, bit 3:
 * prefetchable memory).
 */
#define AMITHLON_PCI_BASE_REGISTER_BITS 0x0000000fU
#define AMITHLON_PCI_BASE_IO 0x00000100U
#define AMITHLON_PCI_BASE_MEMORY 0x00000200U
#define AMITHLON_PCI_BASE_PREFETCH 0x00001000U

/* The release code is given with AMITHLON_PCI_REQUEST and run when the
 * Amiga is reset, to silence a card whose driver has just disappeared. It
 * is a list of register accesses, not machine code:
 *
 *   byte 0   which base address region (0 to 5)
 *   byte 1   0 write, 1 read and discard, 2 wait for "value" microseconds
 *   byte 2   0xa0, 0x90, 0x80: a 1, 2 or 4 byte access, offset in byte 3
 *            0xe0, 0xd0, 0xc0: the same, offset in bytes 4 and 5 (byte 3
 *            unused); anything else ends the list
 *   then     the value, most significant byte first, in 2, 2 or 4 bytes
 *            (a 1 byte value is the first of its two bytes)
 */
#define AMITHLON_PCI_CODE_WRITE 0
#define AMITHLON_PCI_CODE_READ 1
#define AMITHLON_PCI_CODE_WAIT 2
#define AMITHLON_PCI_CODE_LONG_OFFSET 0x40
#define AMITHLON_PCI_CODE_MAX 1024	/* longest list accepted, in bytes */

/* Card memory is reached by its physical address: at start, the emulator
 * maps all of this range from /dev/mem at the same addresses, and an Amiga
 * driver then simply reads and writes the addresses that
 * AMITHLON_PCI_GET_BASE gave it. The original kernel moved every card's
 * memory into the range at boot; amithlon_pci does it for the cards that
 * are left to the Amiga.
 */
#define AMITHLON_PCI_WINDOW_START 0x50000000U
#define AMITHLON_PCI_WINDOW_END   0xb0000000U
/* Card memory is moved to this address or above. Below it, at 0x60000000,
 * the supervisor puts the video memory it invents for the emulator over a
 * piece of the emulator's mapping (supervisor/framebuffer.h, which checks
 * that the two do not meet); originally that was the graphics card's own
 * memory, one more card in the window.
 */
#define AMITHLON_PCI_CARDS_START  0x80000000U

#ifdef __KERNEL__
/* amithlon_pci carries out an AMITHLON_PCI_OP for the module that owns the
 * device it arrived on (amithlon_compat, for /dev/irq31).
 */
long amithlon_pci_op(void __user *argument);
/* amithlon_compat, which maps card memory into the emulator, puts a
 * function here that amithlon_pci calls after it has moved a card.
 */
extern void (*amithlon_pci_window_changed)(void);
#endif

#endif
