/* SPDX-License-Identifier: GPL-2.0-only */
/* What passes between the module amithlon_sg_front and the helper process
 * /cdbridge through /dev/amithlon_sg_backend. It is private to the two and
 * not part of the original Amithlon interface.
 *
 * The emulator sends SCSI commands to the CD-ROM drive with the Linux "sg"
 * interface: it writes a request header (struct sg_io_hdr) to the device
 * and later reads the header back with the result. It is a 32-bit program,
 * so its header is 64 bytes long with 32-bit pointers; a 64-bit program's
 * is 88 bytes. The module accepts the emulator's requests on
 * /dev/amithlon_sg_front and copies the data in and out of the emulator's
 * memory; the bridge performs each command on the real drive's own sg
 * device.
 *
 * There is one front device per CD-ROM unit of the Amiga (up to ASG_UNITS;
 * /dev/sga, /dev/sgb, ... to the emulator) and one backend for all of them.
 * Every open of a front device gets a number of its own, counted over all
 * units, so that a session number alone says which unit a reply is for;
 * the work the bridge fetches names the unit as well.
 *
 *   module to bridge   struct asg_work, fetched with ASG_FETCH: the
 *                      emulator has opened the device, sent a command, or
 *                      closed the device. If the command sends data to the
 *                      drive, the bridge then asks for that data with
 *                      ASG_TAKE.
 *   bridge to module   ASG_START answers an open. For a command, a
 *                      struct asg_reply is written to the device twice:
 *                      first with ASG_ACK when the real drive has accepted
 *                      or refused the command, then with ASG_DONE when it
 *                      has completed, followed by the data that was read
 *                      if the command reads from the drive.
 */
#ifndef AMITHLON_SG_BRIDGE_H
#define AMITHLON_SG_BRIDGE_H

#include <linux/ioctl.h>
#include <linux/types.h>

#define ASG_SLOTS 8             /* commands that can be under way at once, per unit */
#define ASG_UNITS 8             /* CD-ROM units, front devices, at most */
#define ASG_SENSE 128           /* most sense data a command can return */

/* Most data a command can transfer, in either direction: 1 MiB. That is as
 * much as the kernel carries in one command to any drive a PC is likely to
 * have (128 kB to a drive on SATA, 120 kB on USB 2, 1 MiB on USB 3; see
 * cd_bridge.c), so the limit that counts is the kernel's, not this one.
 * Buffers of this size exist only while a command needs them. */
#define ASG_DATA (1024 * 1024)

/* asg_work.op */
#define ASG_COMMAND 1
#define ASG_CLOSE 2
#define ASG_OPEN 3

/* asg_reply.op */
#define ASG_ACK 1
#define ASG_DONE 2

/* The size of struct asg_reply, and the number that must be in its
 * "version" field. */
#define ASG_REPLY_PREFIX 240
#define ASG_REPLY_VERSION 9

struct asg_work {
    __u64 session;              /* one number per open of a front device */
    __u32 ticket;               /* identifies the command in the replies */
    __u32 op;
    __u32 width;                /* size of the caller's header: 64 or 88 */
    __u32 unit;                 /* which front device: 0 for /dev/sga */
    __u32 header[22];           /* the header as written; for ASG_OPEN,
                                 * header[0] is the access mode of the open */
    __u8 command[16];           /* the SCSI command */
};

/* Words of the request header that mean the same in both layouts
 * (struct sg_io_hdr): the direction of the data, one of the SG_DXFER_
 * values; the lengths of command and sense buffer and the count of a
 * scatter list, packed; and the number of bytes of data. */
#define ASG_HEADER_DIRECTION 1
#define ASG_HEADER_LENGTHS 2
#define ASG_HEADER_BYTES 3

/* Is this a direction (SG_DXFER_ value) in which data goes to the drive,
 * or comes from it? "To and from" (-4) is both: the buffer is filled by
 * the caller and then read into, which is how the sg driver has always
 * treated it. */
#define ASG_TO_DRIVE(direction) ((__s32)(direction) == -2 || (__s32)(direction) == -4)
#define ASG_FROM_DRIVE(direction) ((__s32)(direction) == -3 || (__s32)(direction) == -4)

struct asg_reply {
    __u64 session;
    __u32 ticket;
    __u32 op;
    __s32 result;               /* the header size on success, or a negative errno */
    __u32 version;
    __u32 header[22];           /* ASG_DONE: the header to hand back */
    __u8 sense[ASG_SENSE];
    /* ASG_DONE of a command that reads from the drive: the data follows,
     * as many bytes as the request asked for. */
};

/* What the real drive answered to SG_GET_SCSI_ID and SCSI_IOCTL_GET_IDLUN,
 * for the module to answer the emulator's own two requests with. */
struct asg_identity {
    __s32 host, channel, target, lun, type;
    __s16 max_commands, queue_depth;
    __s32 unused[2], dev_id, host_unique;
};

struct asg_start {
    __u64 session;
    __s32 result;               /* 0, or the negative errno of the failed open */
    __u32 reserved;
    struct asg_identity identity;
};

/* The data that a fetched command sends to the drive. It can be asked for
 * once, between ASG_FETCH and the ASG_ACK. */
struct asg_take {
    __u64 session;
    __u32 ticket;
    __u32 bytes;                /* must be the request's own count */
    __u64 buffer;               /* where to put them: a pointer */
};

#define ASG_FETCH _IOR('A', 0x80, struct asg_work)
#define ASG_START _IOW('A', 0x83, struct asg_start)
#define ASG_TAKE _IOW('A', 0x84, struct asg_take)

#endif
