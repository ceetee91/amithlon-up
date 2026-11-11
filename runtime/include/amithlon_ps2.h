/* SPDX-License-Identifier: GPL-2.0-only */
/* What the supervisor and the module amithlon_ps2 exchange: the emulator's
 * accesses to the two I/O ports of the PS/2 controller. Not part of the
 * original interface; docs/INPUT.md explains it.
 */
#ifndef AMITHLON_PS2_H
#define AMITHLON_PS2_H

#include <linux/ioctl.h>
#include <linux/types.h>

/* The control device has major number AMITHLON_MAJOR and this minor. Its
 * node is /ps2-bridge, outside /dev, where the emulator does not look. */
#define AMITHLON_PS2_MINOR 33

#define AMITHLON_PS2_DATA_PORT 0x60
#define AMITHLON_PS2_COMMAND_PORT 0x64      /* the status register when read */

/* One access to a port. For a read the module fills in "value". */
struct amithlon_ps2_access {
    __u8 port;
    __u8 write;
    __u8 value;
};
#define AMITHLON_PS2_ACCESS _IOWR('i', 20, struct amithlon_ps2_access)

/* The keys for the PC itself: volume, screen brightness, keyboard light,
 * and Print Screen (or F13) for a picture of the screen.
 * They mean nothing to the Amiga, so amithlon_ps2 gives them to whoever
 * reads this second device (/hotkeys, userspace/hotkeys.c) and not to the
 * emulator. Its node is /ps2-keys, outside /dev like the control device.
 * Each read() returns whole records, at least one; it waits for one
 * unless the file was opened with O_NONBLOCK.
 */
#define AMITHLON_PS2_KEYS_MINOR 34

struct amithlon_ps2_key {
    __u16 code;             /* KEY_VOLUMEUP and so on, of <linux/input-event-codes.h> */
    __u8 repeat;            /* 1 if the key is held and Linux repeats it */
    __u8 lost;              /* records that did not fit before this one, at most 255 */
    char device[60];        /* the input device's name, cut short if it is longer */
};

#endif
