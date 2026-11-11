// SPDX-License-Identifier: GPL-2.0-only
/* /cdbridge: the process that owns the real CD-ROM drives.
 *
 * The emulator sends its SCSI commands to /dev/sga, /dev/sgb and so on, one
 * for each CD-ROM unit of the Amiga, which are the devices of the module
 * amithlon_sg_front. The module passes each command to this process, which
 * performs it on the kernel's own generic SCSI device of that unit's
 * drive, as an ordinary 64-bit program, and passes the result back.
 * include/amithlon_sg_bridge.h describes what the two exchange.
 *
 * Which commands arrive here is the module's decision (judge() there). This
 * program adds nothing to that but one check: the device it has opened must
 * say that it is a CD-ROM drive (SCSI type 5). To anything else it sends no
 * command at all.
 *
 * How much data one command can carry is up to the kernel's driver for the
 * drive, below the 1 MiB of ASG_DATA: 128 kB for a drive on SATA or IDE
 * (libata's ATA_MAX_SECTORS), 120 kB on USB 2 and 1 MiB on USB 3
 * (usb-storage). A command that asks for more is refused by the kernel when
 * it is submitted; that is printed here, and the emulator's request fails.
 * How long a command may take is the emulator's own figure, handed on as
 * it is (an hour for the commands seen so far), so that blanking or
 * closing a disc is not cut short here.
 *
 * /session starts this program with two pipes: it writes one byte to
 * descriptor 3 when it is ready, and stops when descriptor 4 delivers a
 * byte or is closed.
 *
 * It polls: once a millisecond it looks for a stop request, for work from
 * the module and for commands the drives have completed. When there has
 * been no work for IDLE_AFTER_MS and no command is with a drive, it looks
 * only every IDLE_POLL_MS: a thousand wake-ups a second for a drive that
 * nobody is using were, once the emulator had learned to sleep, the busiest
 * thing on an idle machine. The first command after a pause then waits up
 * to that long, which next to a CD-ROM drive's own times is nothing. The
 * pause is short because AmigaOS asks a drive every few seconds whether
 * its disc is still there, which is work too.
 *
 * Units and drives. /cdinit gives each drive it found at the start a unit,
 * in order, as /dev/cdunitN, and usually leaves one unit or more without a
 * drive. The emulator only looks for its drives when the Amiga starts or is
 * reset, so a unit that is to have a drive later must be there from the
 * start; until it has one it is answered as an empty drive. Each unit is
 * one drive, known by what drive_identity() reads in /sys: for USB the
 * vendor and product numbers and the serial number, otherwise maker,
 * model, revision and the place on the bus. Whatever happens to the other
 * drives, a unit's drive never moves to another unit.
 *
 * A drive can go away while the Amiga runs: a USB drive that gets too
 * little power resets itself, and comes back a moment later as a new
 * device, and a person can pull a drive out and plug it in again. Its old
 * sgN is then gone for good (error 19 or 6 from the kernel), and the
 * kernel gives the drive that comes back another number. So, for each
 * unit:
 *
 *   - From the first such error on, every command is answered here, as a
 *     drive without a disc answers: CHECK CONDITION, "not ready, medium
 *     not present" (2/3A/00). Commands that were with the drive get the
 *     same answer. AmigaOS's CD0: then sees an empty drive.
 *   - /sys is looked through for CD-ROM drives (SCSI type 5) once a
 *     second while a unit's drive is missing, and whenever the kernel
 *     announces a new generic SCSI device (a uevent, read from a netlink
 *     socket). The same drive is taken back under whatever sgN. A drive
 *     that belongs to no unit is new; it is taken by these rules only
 *     (drives_scan()): not while a unit's drive has been away for less
 *     than SWAP_AFTER_MS, for that may be a drive that resets itself and
 *     comes back; then by the first unit whose drive has been away longer
 *     (a person swapping drives), else by the first unit that never had
 *     one. A drive that was there all along without a unit (more drives
 *     than units) is never taken: with two drives and one unit, a reset of
 *     one must not move the Amiga to the other. The node is in a devtmpfs
 *     that this program mounts in a mount table of its own, for /dev is
 *     read-only and has no node for it.
 *   - The first command after that (but INQUIRY, REQUEST SENSE and REPORT
 *     LUNS, as a drive does it) is answered with UNIT ATTENTION, "not
 *     ready to ready change, medium may have changed" (6/28/00), so that
 *     the CD file system reads the disc again. Then the commands go to the
 *     drive as before.
 *
 * The log has a line when a drive is gone and one when a drive is taken,
 * with the unit, its maker, model, sgN and how long it was gone. A command
 * that did not get to the drive or back (a "host status", such as 7 for a
 * USB drive that vanished in the middle of a READ) is answered as a failed
 * command: the emulator goes by the SCSI status, and such a result had
 * none.
 */
#include "sys.h"
#include <sys/stat.h>
#include <linux/fcntl.h>
#include <linux/mount.h>
#include <linux/netlink.h>
#include <scsi/sg.h>
#include "amithlon_sg_bridge.h"

#define READY_FD 3
#define CONTROL_FD 4

#define IDLE_AFTER_MS 200
#define IDLE_POLL_MS 20

/* <scsi/scsi_ioctl.h>, which only exists inside the kernel */
#define SCSI_IOCTL_GET_IDLUN 0x5382

#define TYPE_CDROM 5                    /* SCSI device type */
#define PREVENT_ALLOW_MEDIUM_REMOVAL 0x1e
#define INQUIRY 0x12
#define REQUEST_SENSE 0x03
#define REPORT_LUNS 0xa0

/* Where this program sees every device node of the kernel (see above). */
#define NODES "/compat/devtmpfs"
#define MAX_GENERIC 32
#define SCAN_EVERY_MS 1000
#define SCAN_AFTER_EVENT_MS 3000
#define SWAP_AFTER_MS 5000
#define ID_SIZE 112
#define MAX_OTHERS 8
#define NOTE_EVERY_MS 2000

/* Sense keys and codes of the answers given here. */
#define NOT_READY 2
#define ABORTED_COMMAND 0x0b
#define UNIT_ATTENTION 6
#define NO_MEDIUM 0x3a
#define MEDIUM_CHANGED 0x28

/* For the netlink socket; the C library's headers are not used for it. */
#define AF_NETLINK 16
#define SOCK_DGRAM 2
#define SOCK_NONBLOCK 04000
#define SOCK_CLOEXEC 02000000
#define MSG_DONTWAIT 0x40

_Static_assert(sizeof(struct sg_io_hdr) == 88, "64-bit request header");
_Static_assert(sizeof(struct asg_work) == 128, "work layout");
_Static_assert(sizeof(struct asg_reply) == ASG_REPLY_PREFIX, "reply layout");
_Static_assert(sizeof(struct asg_take) == 24, "take layout");

/* A command a drive is working on. The drive's driver reads and writes
 * "data" and writes the sense data of "reply" directly, and the reply goes
 * to the module together with the data behind it, in one write. */
struct command {
    int active;
    __u32 ticket;               /* the module's number for it */
    __s32 pack_id;              /* our number for it on the drive's device */
    __u32 width;
    __u32 header[22];           /* the emulator's header as it was written */
    __u8 cdb[16];
    struct asg_reply reply;
    __u8 data[ASG_DATA];
};

_Static_assert(__builtin_offsetof(struct command, data) ==
               __builtin_offsetof(struct command, reply) + ASG_REPLY_PREFIX, "data follows the reply");

/* One CD-ROM unit: /dev/sga for unit 0, and so on. */
struct unit {
    unsigned int number;
    char name[12];              /* "/dev/sga", for the log */
    long drive;                 /* the drive's sg device while the emulator has the unit open */
    __u64 session;              /* the open the emulator currently has, or 0 */
    int tray_locked;            /* the emulator's software has locked the tray */
    /* The drive: where to open it, and what it is. drive_id is empty
     * while the unit has never had one. */
    char drive_path[48];
    char drive_name[16];        /* "sg1" */
    char drive_what[80];        /* maker and model */
    char drive_id[ID_SIZE];     /* what tells the drive from others (drive_identity()) */
    struct asg_identity identity;
    int missing;                /* the drive is gone; commands are answered here */
    long missing_since;
    int attention;              /* a drive came back: UNIT ATTENTION is owed */
    /* 8 MiB that cost nothing until a command uses them: the kernel gives
     * a program memory for the pages it touches. */
    struct command commands[ASG_SLOTS];
};

static struct unit units[ASG_UNITS];
static unsigned int unit_count;
static __s32 next_pack_id = 1;
static long backend = -1;       /* /dev/amithlon_sg_backend */
static __u32 complaints[256];   /* per command number: failures printed so far */
static int nodes;               /* NODES is mounted */
static long uevents = -1;       /* the kernel's announcements of new devices, or -1 */
static long next_scan, scan_until, next_note;
static int take_image = 1, take_real = 1;   /* which kinds of drive amithlon.cd= allows */
static char other_ids[MAX_OTHERS][ID_SIZE]; /* drives there without a unit (drives_scan()) */
static unsigned int others;

/* An answer given here, with the data a command that reads gets: none,
 * which reads as zeros. The pages are never written, and so cost nothing. */
static struct {
    struct asg_reply reply;
    __u8 data[ASG_DATA];
} here;

_Static_assert(__builtin_offsetof(__typeof__(here), data) == ASG_REPLY_PREFIX, "data follows the reply");

static long now_ms(void)
{
    long time[2] = {0, 0};

    (void)sys(__NR_clock_gettime, 1 /* CLOCK_MONOTONIC */, time);
    return time[0] * 1000 + time[1] / 1000000;
}

__attribute__((noreturn))
static void fatal(const char *what, long value)
{
    print("cdbridge: %s (%ld); stopping\n", what, value);
    (void)sys(__NR_exit, 1);
    __builtin_unreachable();
}

/* A failure that software on the Amiga may run into again and again is
 * printed the 1st, 2nd, 4th, 8th time and so on, for each command number.
 * Returns the count if this is such a time, or 0. */
static __u32 worth_printing(__u8 opcode)
{
    __u32 count = ++complaints[opcode];

    return (count & (count - 1)) ? 0 : count;
}

/* "12 00 00 00 ff 00": the command for a message. */
static const char *command_text(const struct command *command, char text[52])
{
    unsigned int length = command->header[ASG_HEADER_LENGTHS] & 255, used = 0;

    for (unsigned int i = 0; i < length && i < sizeof(command->cdb); ++i) {
        text[used++] = "0123456789abcdef"[command->cdb[i] >> 4];
        text[used++] = "0123456789abcdef"[command->cdb[i] & 15];
        text[used++] = ' ';
    }
    text[used ? used - 1 : 0] = 0;
    return text;
}

/* The number of bytes a request transfers to the drive, or from it. */
static __u32 bytes_to_drive(const __u32 *header)
{
    return ASG_TO_DRIVE(header[ASG_HEADER_DIRECTION]) ? header[ASG_HEADER_BYTES] : 0;
}

static __u32 bytes_from_drive(const __u32 *header)
{
    return ASG_FROM_DRIVE(header[ASG_HEADER_DIRECTION]) ? header[ASG_HEADER_BYTES] : 0;
}

/* Sends a reply to the module, with the bytes of data that follow it in
 * memory. A reply that comes too late, because the emulator has closed the
 * device meanwhile, is refused with ESTALE; that is not an error. */
static void post(struct asg_reply *reply, unsigned long data_bytes)
{
    unsigned long bytes = ASG_REPLY_PREFIX + data_bytes;
    long result;

    reply->version = ASG_REPLY_VERSION;
    result = sys(__NR_write, backend, reply, bytes);
    if (result != (long)bytes && result != -ESTALE)
        fatal("the module refused a reply", result);
}

/* Answers a command here, without the drive, with CHECK CONDITION and
 * this sense data, the way the module answers a command it does not pass
 * on (answer_unknown() there). "acked": the module was told already that
 * the drive took the command. */
static void answer(__u64 session, __u32 ticket, __u32 width, const __u32 *header, int acked, __u8 key, __u8 code,
                   __u8 qualifier)
{
    struct asg_reply *reply = &here.reply;
    unsigned int word = width == 64 ? 11 : 16;
    __u32 room = header[ASG_HEADER_LENGTHS] >> 8 & 0xff;

    if (room > 18)
        room = 18;
    memset(reply, 0, sizeof(*reply));
    reply->session = session;
    reply->ticket = ticket;
    reply->result = (__s32)width;
    if (!acked) {
        reply->op = ASG_ACK;
        post(reply, 0);
    }
    reply->op = ASG_DONE;
    memcpy(reply->header, header, width);
    /* status (CHECK CONDITION), "masked status", message status, bytes
     * of sense data; host status 0, driver status 8 ("there is sense
     * data"); nothing transferred; no time taken; "something abnormal" */
    reply->header[word] = 2 | 1 << 8 | room << 24;
    reply->header[word + 1] = 8 << 16;
    reply->header[word + 2] = header[ASG_HEADER_BYTES];
    reply->header[word + 3] = 0;
    reply->header[word + 4] = SG_INFO_CHECK;
    reply->sense[0] = 0x70;     /* current error, fixed format */
    reply->sense[2] = key;
    reply->sense[7] = 10;       /* additional length */
    reply->sense[12] = code;
    reply->sense[13] = qualifier;
    post(reply, bytes_from_drive(header));
}

/* Reads a file of /sys/DIRECTORY into "text", without the spaces and the
 * newline at its end; empty if there is none. */
static const char *sys_file(const char *directory, const char *file, char *text, unsigned long size)
{
    char path[320];
    long fd, length = 0;

    (void)format(path, sizeof(path), "/sys/%s/%s", directory, file);
    fd = sys(__NR_open, path, O_RDONLY);
    if (fd >= 0) {
        length = sys(__NR_read, fd, text, size - 1);
        (void)sys(__NR_close, fd);
    }
    if (length < 0)
        length = 0;
    while (length > 0 && (text[length - 1] == ' ' || text[length - 1] == '\n'))
        --length;
    text[length] = 0;
    return text;
}

/* Reads one of the files of a generic SCSI device in /sys, as sys_file(). */
static const char *sys_text(int number, const char *file, char *text, unsigned long size)
{
    char directory[64];

    (void)format(directory, sizeof(directory), "class/scsi_generic/sg%d/device", number);
    return sys_file(directory, file, text, size);
}

/* Is this model name that of the drive /cdinit makes of the image file? */
static int is_image(const char *model)
{
    return model[0] == 'F' && model[1] == 'i' && model[2] == 'l' && model[3] == 'e' &&
           model[4] == '-' && model[5] == 'C' && model[6] == 'D';
}

/* What tells one drive from another, whatever sgN the kernel gives it
 * (empty if sgN is not there): for a drive on USB, its USB device's
 * vendor and product numbers and serial number (or, without a serial
 * number, the port it is on); for any other drive, its maker, model and
 * firmware revision and where it is on the bus, the path in /sys up to the
 * SCSI host, which for SATA is the port. The USB device is the nearest
 * directory above the drive in /sys that has an idVendor file. */
static void drive_identity(int number, char *out, unsigned long size)
{
    char link[256], path[256], text[64], vendor[16], product[16], serial[64];
    unsigned int length = 0, cut = 0, usb = 0, host = 0;
    long got;

    out[0] = 0;
    (void)format(path, sizeof(path), "/sys/class/scsi_generic/sg%d", number);
    got = sys(__NR_readlink, path, link, sizeof(link) - 1);
    if (got <= 0)
        return;
    link[got] = 0;
    /* "../../devices/pci0000:00/.../1-1/1-1:1.0/host4/target4:0:0/4:0:0:0/scsi_generic/sg1" */
    while (link[cut] == '.' || link[cut] == '/')
        ++cut;
    while (link[cut] && length + 1 < sizeof(path))
        path[length++] = link[cut++];
    path[length] = 0;
    for (unsigned int i = 1; i <= length && !host; ++i) {
        if (path[i] != '/' && path[i])
            continue;
        if (i < length && path[i + 1] == 'h' && path[i + 2] == 'o' && path[i + 3] == 's' && path[i + 4] == 't' &&
            path[i + 5] >= '0' && path[i + 5] <= '9')
            host = i;
        path[i] = 0;
        if (sys_file(path, "idVendor", text, sizeof(text))[0])
            usb = i;
        if (i < length)
            path[i] = '/';
    }
    if (usb) {
        unsigned int port = usb;

        path[usb] = 0;
        while (port && path[port - 1] != '/')
            --port;
        (void)sys_file(path, "idVendor", vendor, sizeof(vendor));
        (void)sys_file(path, "idProduct", product, sizeof(product));
        if (sys_file(path, "serial", serial, sizeof(serial))[0])
            (void)format(out, (unsigned int)size, "USB %s:%s serial %s", vendor, product, serial);
        else
            (void)format(out, (unsigned int)size, "USB %s:%s at port %s", vendor, product, path + port);
    } else {
        char model[48], revision[16];
        unsigned int from = host;

        /* The last two parts of the path before the host: the controller
         * and the port, as "0000:00:1f.2/ata2". */
        for (int parts = 0; from > 0 && parts < 3;)
            if (path[--from] == '/' && ++parts == 3)
                ++from;
        if (host)
            path[host] = 0;
        (void)format(out, (unsigned int)size, "%s %s %s at %s", sys_text(number, "vendor", text, sizeof(text)),
                     sys_text(number, "model", model, sizeof(model)),
                     sys_text(number, "rev", revision, sizeof(revision)), host ? path + from : "?");
    }
}

/* Notes which sgN the unit's drive is, its maker and model, and what tells
 * it from other drives, for the log and for knowing it again. */
static void drive_describe(struct unit *u, int number)
{
    char vendor[32], model[48];

    (void)format(u->drive_name, sizeof(u->drive_name), "sg%d", number);
    (void)format(u->drive_what, sizeof(u->drive_what), "%s %s", sys_text(number, "vendor", vendor, sizeof(vendor)),
                 sys_text(number, "model", model, sizeof(model)));
    drive_identity(number, u->drive_id, sizeof(u->drive_id));
}

/* The sgN of an open descriptor or a node, from its device number. */
static int generic_number(const struct stat *node)
{
    return (int)((node->st_rdev & 0xff) | (node->st_rdev >> 12 & ~0xffUL));
}

/* Opens the unit's drive at drive_path and sets it up; returns the
 * descriptor or a negative errno value. "quiet": a device that is not a
 * CD-ROM drive is not worth a line. */
static long drive_attach(struct unit *u, int quiet)
{
    struct asg_identity found = {0};
    struct stat node;
    int one = 1;
    long fd = sys(__NR_open, u->drive_path, O_RDWR | O_NONBLOCK), result;

    if (fd < 0)
        return fd;
    result = sys(__NR_ioctl, fd, SG_GET_SCSI_ID, &found);
    if (!result && found.type != TYPE_CDROM) {
        if (!quiet)
            print("cdbridge: %s is a device of SCSI type %d, not a CD-ROM drive (5); it is left alone\n",
                  u->drive_path, found.type);
        result = -ENODEV;
    }
    if (!result)
        result = sys(__NR_ioctl, fd, SCSI_IOCTL_GET_IDLUN, &found.dev_id);
    /* Match results to commands by number, and allow several commands to
     * be queued, as the emulator asks of its device. */
    if (!result)
        result = sys(__NR_ioctl, fd, SG_SET_FORCE_PACK_ID, &one);
    if (!result)
        result = sys(__NR_ioctl, fd, SG_SET_COMMAND_Q, &one);
    if (result) {
        (void)sys(__NR_close, fd);
        return result;
    }
    u->identity = found;
    if (!sys(__NR_fstat, fd, &node))
        drive_describe(u, generic_number(&node));
    return fd;
}

/* The CD-ROM drives of the kinds amithlon.cd= allows (real ones, the image
 * file) that /sys shows now: their sgN and what tells them apart. Returns
 * how many. */
static unsigned int drives_present(int numbers[], char ids[][ID_SIZE], unsigned int room)
{
    unsigned int count = 0;

    for (int number = 0; number < MAX_GENERIC && count < room; ++number) {
        char text[48];
        int image;

        if (sys_text(number, "type", text, sizeof(text))[0] != '5' || text[1])
            continue;
        image = is_image(sys_text(number, "model", text, sizeof(text)));
        if (image ? !take_image : !take_real)
            continue;
        drive_identity(number, ids[count], ID_SIZE);
        if (ids[count][0])
            numbers[count++] = number;
    }
    return count;
}

/* The unit's drive has gone away: what it was working on, and everything
 * until a drive is back, is answered here as by a drive without a disc. */
static void unit_lost(struct unit *u, long error)
{
    if (u->drive >= 0)
        (void)sys(__NR_close, u->drive);
    u->drive = -1;
    for (unsigned int i = 0; i < ASG_SLOTS; ++i) {
        struct command *command = &u->commands[i];

        if (command->active)
            answer(u->session, command->ticket, command->width, command->header, 1, NOT_READY, NO_MEDIUM, 0);
        command->active = 0;
    }
    if (u->missing)
        return;
    u->missing = 1;
    u->attention = 0;
    u->missing_since = now_ms();
    next_scan = u->missing_since + SCAN_EVERY_MS;
    print("cdbridge: %s: the drive (%s, %s) is gone (error %ld); AmigaOS is told there is no disc until it is "
          "back%s\n", u->name, u->drive_what, u->drive_name, -error,
          nodes ? "" : ", but it cannot be opened again: no devtmpfs");
    if (others)
        print("cdbridge: %u other CD-ROM drive%s there while it was in use; never taken in its place\n",
              others, others == 1 ? " was" : "s were");
}

/* Gives the unit the drive sgN; "how" says why, for the log. Returns 1 if
 * it could be opened. */
static int unit_take(struct unit *u, int number, const char *how)
{
    long fd, time = now_ms(), away = u->missing ? time - u->missing_since : 0;
    int first = !u->drive_id[0];

    (void)format(u->drive_path, sizeof(u->drive_path), NODES "/sg%d", number);
    fd = drive_attach(u, 1);
    if (fd < 0)
        return 0;       /* tried again at the next look */
    u->missing = 0;
    u->attention = 1;
    if (first)
        print("cdbridge: %s: a drive plugged in is taken: %s, %s, %s; AmigaOS has it as cdrom.device unit %u\n",
              u->name, u->drive_what, u->drive_name, u->drive_id, u->number);
    else
        print("cdbridge: %s: %s after %lu.%lu s: %s, %s%s%s; AmigaOS is told that the disc may have changed\n",
              u->name, how, (unsigned long)away / 1000, (unsigned long)away % 1000 / 100, u->drive_what,
              u->drive_name, text_equal(how, "the same drive is back") ? "" : ", ",
              text_equal(how, "the same drive is back") ? "" : u->drive_id);
    if (u->session)
        u->drive = fd;
    else
        (void)sys(__NR_close, fd);
    return 1;
}

/* Looks through /sys for the CD-ROM drives there and gives drives to
 * units, by these rules only:
 *   - a unit's own drive, known by drive_identity(), is taken back by it
 *     under whatever sgN, at once;
 *   - a drive that belongs to no unit and was not there all along (see
 *     below) is new. It waits while a unit's drive has been away for less
 *     than SWAP_AFTER_MS, so that a drive that resets itself is taken back
 *     before a new one could take its place; then it goes to the first
 *     unit whose drive is away (a person swapping drives), else to the
 *     first unit that never had one, else nowhere (it is noted).
 * The drives that are there without a unit are noted, and never taken:
 * with two drives and one unit, a reset of one must not move the Amiga to
 * the other. Only a look at a moment when every unit's drive is itself in
 * /sys counts. The loss of a drive is noticed with the next command, which
 * can be seconds later, and a drive plugged in meanwhile, by a person
 * swapping drives, must not count as one that was there all along. A drive
 * that is unplugged or resets leaves /sys at once, and a new one takes a
 * second or more to appear. */
static void drives_scan(void)
{
    static char ids[MAX_GENERIC][ID_SIZE];
    int numbers[MAX_GENERIC], fresh[MAX_GENERIC];
    unsigned int count, fresh_count = 0, mine = 1, young = 0, lost = 0;
    long time;

    count = drives_present(numbers, ids, MAX_GENERIC);
    for (unsigned int i = 0; i < count; ++i) {
        struct unit *owner = 0;
        int known = 0;

        for (unsigned int n = 0; n < unit_count && !owner; ++n)
            if (units[n].drive_id[0] && text_equal(ids[i], units[n].drive_id))
                owner = &units[n];
        if (owner) {
            if (owner->missing && nodes)
                (void)unit_take(owner, numbers[i], "the same drive is back");
            continue;
        }
        for (unsigned int j = 0; j < others && !known; ++j)
            known = text_equal(ids[i], other_ids[j]);
        if (!known)
            fresh[fresh_count++] = (int)i;
    }
    time = now_ms();
    for (unsigned int n = 0; n < unit_count; ++n) {
        struct unit *u = &units[n];
        int there = 0;

        if (u->missing) {
            young |= time - u->missing_since < SWAP_AFTER_MS;
            lost = 1;
            continue;
        }
        for (unsigned int i = 0; i < count && u->drive_id[0] && !there; ++i)
            there = text_equal(ids[i], u->drive_id);
        if (u->drive_id[0] && !there)
            mine = 0;
    }
    for (unsigned int f = 0; f < fresh_count && !young && nodes; ++f) {
        struct unit *target = 0;
        unsigned int i = (unsigned int)fresh[f];

        for (unsigned int n = 0; n < unit_count && !target; ++n)
            if (units[n].missing)
                target = &units[n];
        for (unsigned int n = 0; n < unit_count && !target; ++n)
            if (!units[n].drive_id[0])
                target = &units[n];
        if (target) {
            (void)unit_take(target, numbers[i], "another drive, plugged in after the first went away, is taken");
        } else if (!lost && mine) {
            char vendor[32], model[48];

            /* Noted below, so said once. */
            print("cdbridge: a CD-ROM drive plugged in finds every unit taken and is left alone: %s %s, sg%d, %s "
                  "(amithlon.cd_units= gives more units)\n", sys_text(numbers[i], "vendor", vendor, sizeof(vendor)),
                  sys_text(numbers[i], "model", model, sizeof(model)), numbers[i], ids[i]);
        }
    }
    lost = 0;
    for (unsigned int n = 0; n < unit_count; ++n)
        lost |= (unsigned int)units[n].missing;
    if (lost || !mine)
        return;
    /* Every unit's drive is there: the drives without a unit are the ones
     * that were there all along. */
    others = 0;
    for (unsigned int i = 0; i < count && others < MAX_OTHERS; ++i) {
        int owned = 0;

        for (unsigned int n = 0; n < unit_count && !owned; ++n)
            owned = units[n].drive_id[0] && text_equal(ids[i], units[n].drive_id);
        if (!owned)
            memcpy(other_ids[others++], ids[i], ID_SIZE);
    }
}

/* Whether the kernel has announced a new or removed generic SCSI device
 * since the last call. Reads all the announcements waiting. */
static int uevents_read(void)
{
    static char message[4096];
    static const char wanted[] = "SUBSYSTEM=scsi_generic";
    int seen = 0;
    long got;

    while (uevents >= 0 && (got = sys(__NR_recvfrom, uevents, message, sizeof(message), MSG_DONTWAIT, 0, 0)) > 0) {
        for (long at = 0; at + (long)sizeof(wanted) - 1 <= got && !seen; ++at) {
            long same = 0;

            while (wanted[same] && message[at + same] == wanted[same])
                ++same;
            seen = !wanted[same];
        }
    }
    return seen;
}

/* Called on every turn of the main loop, and with "command" when the
 * emulator has sent a command: looks through /sys when there is a reason
 * to, at most once a second (drives_scan()). The reasons: a unit's drive
 * is missing; the kernel announced a device in the last few seconds; a
 * unit has no drive and the announcements cannot be read; and, at most
 * every NOTE_EVERY_MS, commands, which come anyway (AmigaOS asks every few
 * seconds) and so cost no wake-up, for noting the drives that are there. */
static void drives_check(int command)
{
    long time = now_ms();
    int due = 0;

    if (uevents_read()) {
        scan_until = time + SCAN_AFTER_EVENT_MS;
        next_scan = time;
    }
    for (unsigned int n = 0; n < unit_count; ++n)
        due |= units[n].missing || (uevents < 0 && !units[n].drive_id[0]);
    due |= time < scan_until;
    if (command && time >= next_note) {
        next_note = time + NOTE_EVERY_MS;
        due = 1;
        next_scan = time;
    }
    if (!due || time < next_scan)
        return;
    next_scan = time + SCAN_EVERY_MS;
    drives_scan();
}

/* What the module answers the emulator's SG_GET_SCSI_ID and
 * SCSI_IOCTL_GET_IDLUN with. The emulator numbers its SCSI devices by the
 * address in there (host, channel, target, lun) and drops a device whose
 * address it has seen already, so every unit must have one of its own: the
 * drive's, if it has one now, or else host 255 (more SCSI hosts than a
 * machine ever has) with the unit as target and lun. */
static struct asg_identity unit_identity(const struct unit *u)
{
    struct asg_identity made = {.host = 255, .target = (__s32)(u->number % 8), .lun = (__s32)(u->number / 8),
                                .type = TYPE_CDROM};

    if (u->drive >= 0)
        return u->identity;
    made.dev_id = (__s32)((__u32)made.target | (__u32)made.lun << 8 | 255U << 24);
    return made;
}

/* The emulator has opened a unit: open its real drive and report its
 * identity.
 *
 * The drive is opened for reading and writing whatever the emulator asked
 * for (it asks for both, mode 2; the first open is reported). To the sg
 * driver the difference is which commands a program without privileges
 * may send, and this one has them all (CAP_SYS_RAWIO, checked in
 * scsi_cmd_allowed()), but a drive that is to be written to should not
 * depend on that.
 *
 * A unit without a drive does not make the open fail: the emulator opens
 * its devices once, at the Amiga's start, and AmigaOS would have no CD0:
 * until the next reset. The open succeeds, and the commands are answered
 * as by an empty drive until one is there. */
static void drive_open(struct unit *u, const struct asg_work *work)
{
    static int reported;
    struct asg_start start = {0};
    long result = 0;

    if (u->session || u->drive >= 0)
        fatal("a unit was opened twice", u->number);
    u->session = work->session;
    start.session = u->session;
    if (!u->missing && u->drive_id[0]) {
        result = drive_attach(u, 0);
        if (result >= 0) {
            u->drive = result;
            result = 0;
        } else if (result == -ENODEV || result == -ENXIO || result == -ENOENT) {
            /* ENOENT: a node in NODES goes with its device. */
            unit_lost(u, result);
            result = 0;
        }
    }
    if (u->missing)
        drives_scan();
    if (result)
        print("cdbridge: %s: could not open the drive (error %ld)\n", u->name, -result);
    else if (!reported && u->drive >= 0)
        print("cdbridge: the drive is open for reading and writing (the emulator asked for access mode %u)\n",
              work->header[0]);
    reported |= u->drive >= 0;
    u->tray_locked = 0;
    start.identity = unit_identity(u);
    start.result = (__s32)(result < 0 ? result : 0);
    result = sys(__NR_ioctl, backend, ASG_START, &start);
    if (result && result != -ESTALE)
        fatal("the module refused the answer to an open", result);
}

/* The emulator has closed a unit, or the Amiga was reset. If its software
 * had locked the tray, the drive would keep it locked until the power goes
 * off, for there is nobody left to unlock it: that is done here. */
static void drive_close(struct unit *u)
{
    if (u->drive >= 0 && u->tray_locked) {
        __u8 cdb[6] = {PREVENT_ALLOW_MEDIUM_REMOVAL, 0, 0, 0, 0, 0}, sense[32];
        struct sg_io_hdr request = {0};

        request.interface_id = 'S';
        request.dxfer_direction = SG_DXFER_NONE;
        request.cmd_len = sizeof(cdb);
        request.cmdp = cdb;
        request.mx_sb_len = sizeof(sense);
        request.sbp = sense;
        request.timeout = 5000;
        if (sys(__NR_ioctl, u->drive, SG_IO, &request) == 0 && !request.status)
            print("cdbridge: %s: the tray was left locked; unlocked\n", u->name);
    }
    if (u->drive >= 0)
        (void)sys(__NR_close, u->drive);
    u->drive = -1;
    u->session = 0;
    u->tray_locked = 0;
    for (unsigned int i = 0; i < ASG_SLOTS; ++i)
        u->commands[i].active = 0;
}

/* The emulator has sent a command: start it on the unit's real drive and
 * tell the module whether the drive took it. */
static void command_submit(struct unit *u, const struct asg_work *work)
{
    struct asg_reply ack = {0};
    struct sg_io_hdr request = {0};
    struct command *command = 0;
    /* The timeout is the eighth word of a 32-bit header and the eleventh
     * of a 64-bit one, whose three pointers are twice as large. */
    unsigned int timeout_word = work->width == 64 ? 7 : 10;
    __u32 sense_room = work->header[ASG_HEADER_LENGTHS] >> 8 & 0xff;
    long result = 0;

    if (!u->session || u->session != work->session)
        fatal("a command arrived for a unit that is not open", u->number);
    ack.session = u->session;
    ack.ticket = work->ticket;
    ack.op = ASG_ACK;

    drives_check(1);
    if (u->drive < 0) {
        answer(u->session, work->ticket, work->width, work->header, 0, NOT_READY, NO_MEDIUM, 0);
        return;
    }
    if (u->attention && work->command[0] != INQUIRY && work->command[0] != REQUEST_SENSE &&
        work->command[0] != REPORT_LUNS) {
        u->attention = 0;
        answer(u->session, work->ticket, work->width, work->header, 0, UNIT_ATTENTION, MEDIUM_CHANGED, 0);
        return;
    }

    for (unsigned int i = 0; i < ASG_SLOTS && !command; ++i)
        if (!u->commands[i].active)
            command = &u->commands[i];
    if (!command || work->header[ASG_HEADER_BYTES] > ASG_DATA) {
        ack.result = command ? -ENOMEM : -EAGAIN;
        post(&ack, 0);
        return;
    }
    command->ticket = work->ticket;
    command->width = work->width;
    command->pack_id = next_pack_id;
    next_pack_id = next_pack_id == 0x7fffffff ? 1 : next_pack_id + 1;
    memcpy(command->header, work->header, sizeof(command->header));
    memcpy(command->cdb, work->command, sizeof(command->cdb));
    memset(&command->reply, 0, sizeof(command->reply));

    if (bytes_to_drive(work->header)) {
        /* The data for the drive is still in the module. */
        struct asg_take take = {u->session, work->ticket, work->header[ASG_HEADER_BYTES],
                                (__u64)(unsigned long)command->data};

        result = sys(__NR_ioctl, backend, ASG_TAKE, &take);
        if (result == -ESTALE)
            return;         /* the emulator has closed the device meanwhile */
        if (result)
            fatal("could not get a command's data from the module", result);
    } else if (bytes_from_drive(work->header)) {
        /* What the drive does not fill in reads as zero. */
        memset(command->data, 0, work->header[ASG_HEADER_BYTES]);
    }

    request.interface_id = 'S';
    request.dxfer_direction = (int)work->header[ASG_HEADER_DIRECTION];
    request.cmd_len = (unsigned char)(work->header[ASG_HEADER_LENGTHS] & 0xff);
    request.mx_sb_len = (unsigned char)(sense_room < ASG_SENSE ? sense_room : ASG_SENSE);
    request.dxfer_len = work->header[ASG_HEADER_BYTES];
    request.dxferp = command->data;
    request.cmdp = command->cdb;
    request.sbp = command->reply.sense;
    request.timeout = work->header[timeout_word];
    request.pack_id = command->pack_id;
    request.usr_ptr = command;
    result = sys(__NR_write, u->drive, &request, sizeof(request));
    if (result == (long)sizeof(request)) {
        command->active = 1;
        ack.result = (__s32)work->width;
    } else if (result == -ENODEV || result == -ENXIO) {
        /* The drive has gone away. */
        unit_lost(u, result);
        answer(u->session, work->ticket, work->width, work->header, 0, NOT_READY, NO_MEDIUM, 0);
        return;
    } else if (result < 0) {
        __u32 count = worth_printing(command->cdb[0]);
        char text[52];

        /* The kernel's own refusal, before the drive has seen anything.
         * EINVAL: more data than the drive's driver carries in one
         * command. */
        if (count)
            print("cdbridge: the kernel did not take command %s with %u bytes of data, direction %d: error %ld (%u so far)\n",
                  command_text(command, text), work->header[ASG_HEADER_BYTES],
                  (int)work->header[ASG_HEADER_DIRECTION], -result, count);
        ack.result = (__s32)result;
    } else {
        fatal("the drive took part of a request", result);
    }
    post(&ack, 0);
}

/* The reply to "READ TOC, session information" (command 43 with control
 * byte 40, 804 bytes) of a single-session disc, as QEMU's drive gives it,
 * names no track. The emulator was written for drives that put the first
 * track of the session there, with its control field, and does not find
 * the data track otherwise. Only that one reply is changed.
 */
static void fix_session_info(const struct sg_io_hdr *done, const struct command *command, __u8 *data)
{
    static const __u8 cdb[10] = {0x43, 0, 0, 0, 0, 0, 0, 3, 0x24, 0x40};
    static const __u8 expected[12] = {0, 10, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0};

    if (done->dxfer_direction != SG_DXFER_FROM_DEV || done->cmd_len != 10 ||
        (done->mx_sb_len != 32 && done->mx_sb_len != 128) || done->iovec_count ||
        done->dxfer_len != 804 || done->timeout != 3600000 || done->flags ||
        done->status || done->masked_status || done->msg_status || done->sb_len_wr ||
        done->host_status || done->driver_status || done->resid || done->info)
        return;
    for (unsigned int i = 0; i < sizeof(cdb); ++i)
        if (command->cdb[i] != cdb[i])
            return;
    for (unsigned int i = 0; i < sizeof(expected); ++i)
        if (data[i] != expected[i])
            return;
    data[5] = 0x14;     /* a data track */
    data[6] = 1;        /* track 1 */
}

/* A drive on SATA or IDE that refuses a command as one it does not have,
 * or for a wrong field in it, has its sense data handed back by the kernel
 * with the status GOOD: when the kernel's SCSI layer looks at such sense
 * data it marks the result (scsi_check_sense()), and the ATA layer sets
 * CHECK CONDITION only in a result that is still empty
 * (atapi_qc_complete()). The emulator goes by the status, so AmigaOS was
 * told that playing audio had worked on a drive that cannot do it. A
 * result with the status GOOD and sense data of a current error gets the
 * status that belongs to it.
 */
static void fix_status(struct sg_io_hdr *done, const __u8 *sense)
{
    unsigned int key;

    if (done->status || done->host_status || done->sb_len_wr < 3)
        return;
    if ((sense[0] & 0x7f) == 0x70)
        key = sense[2] & 15;        /* fixed format */
    else if ((sense[0] & 0x7f) == 0x72)
        key = sense[1] & 15;        /* descriptor format */
    else
        return;
    if (key < 2)
        return;                     /* no sense, or an error the drive recovered from */
    done->status = 2;               /* CHECK CONDITION */
    done->masked_status = 1;        /* the same, as the first sg interface had it */
}

/* A command that did not get to the drive or back (a host status, or a
 * driver status other than "there is sense data") and has no SCSI status:
 * a USB drive that vanished in the middle of a READ comes back like that,
 * with host status 7, as does a time limit that ran out (3). The emulator
 * goes by the status, and would hand such a result to AmigaOS as a
 * command that worked, with whatever the buffer held. It gets CHECK
 * CONDITION with "aborted command" (B/00/00), which software on the Amiga
 * takes as a failed command, as it takes a refused one; nothing was
 * transferred. A command the drive gave a status keeps it.
 */
static void fix_failure(struct sg_io_hdr *done, struct command *command)
{
    __u8 *sense = command->reply.sense;
    unsigned int room = done->mx_sb_len < 18 ? done->mx_sb_len : 18;

    if (done->status)
        return;
    memset(sense, 0, ASG_SENSE);
    sense[0] = 0x70;
    sense[2] = ABORTED_COMMAND;
    sense[7] = 10;
    done->status = 2;               /* CHECK CONDITION */
    done->masked_status = 1;
    done->sb_len_wr = (unsigned char)room;
    done->host_status = 0;
    done->driver_status = 8;        /* there is sense data */
    done->resid = (int)done->dxfer_len;
    done->info |= SG_INFO_CHECK;
}

/* Collects the commands the unit's drive has completed and sends their
 * results to the module. */
static void commands_complete(struct unit *u)
{
    for (unsigned int i = 0; i < ASG_SLOTS; ++i) {
        struct command *command = &u->commands[i];
        struct asg_reply *reply = &command->reply;
        struct sg_io_hdr done = {0};
        /* The kernel fills in five words of the header on completion,
         * from the status to "info". They come after the header's four
         * pointers and so start at word 11 of a 32-bit header and at
         * word 16 of a 64-bit one. */
        unsigned int result_word = command->width == 64 ? 11 : 16;
        __u32 words[22];
        long result;

        if (!command->active)
            continue;
        done.interface_id = 'S';
        done.dxfer_direction = SG_DXFER_NONE;
        done.pack_id = command->pack_id;
        result = sys(__NR_read, u->drive, &done, sizeof(done));
        if (result == -EAGAIN)
            continue;
        if (result == -ENODEV || result == -ENXIO) {
            unit_lost(u, result);
            return;
        }
        if (result != (long)sizeof(done) || done.usr_ptr != command || done.pack_id != command->pack_id)
            fatal("unexpected answer from the drive", result);

        /* The sense data is in the reply already. */
        reply->session = u->session;
        reply->ticket = command->ticket;
        reply->op = ASG_DONE;
        reply->result = (__s32)command->width;
        memcpy(reply->header, command->header, command->width);
        fix_status(&done, reply->sense);

        /* A drive that answers "no" (a status with sense data) is the
         * business of the software on the Amiga. A command that did not
         * get to the drive or back is worth a line: a time limit that ran
         * out, a cable, a USB device that gave up. */
        if (done.host_status || (done.driver_status & ~0x08)) {
            __u32 count = worth_printing(command->cdb[0]);
            char text[52];

            if (count)
                print("cdbridge: command %s did not complete: host status %u, driver status %u, after %u ms (%u so far)\n",
                      command_text(command, text), (unsigned int)done.host_status,
                      (unsigned int)done.driver_status, done.duration, count);
            fix_failure(&done, command);
        } else if (command->cdb[0] == PREVENT_ALLOW_MEDIUM_REMOVAL && !done.status && !done.driver_status) {
            u->tray_locked = command->cdb[4] & 1;
        }
        memcpy(words, &done, sizeof(done));
        for (unsigned int word = 0; word < 5; ++word)
            reply->header[result_word + word] = words[16 + word];
        fix_session_info(&done, command, command->data);
        post(reply, bytes_from_drive(command->header));
        command->active = 0;
    }
}

/* The kernel's announcements of devices, for noticing a drive that is
 * plugged in; -1 if they cannot be had (then /sys is looked through once a
 * second while a unit has no drive). */
static long uevents_open(void)
{
    struct sockaddr_nl address = {.nl_family = AF_NETLINK, .nl_groups = 1};
    long fd = sys(__NR_socket, AF_NETLINK, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT);

    if (fd < 0)
        return fd;
    if (sys(__NR_bind, fd, &address, sizeof(address))) {
        (void)sys(__NR_close, fd);
        return -1;
    }
    return fd;
}

/* The number of units: the module's parameter, which /cdinit set. */
static unsigned int units_configured(void)
{
    char text[16];
    unsigned int count = 0;

    (void)sys_file("module/amithlon_sg_front/parameters", "units", text, sizeof(text));
    for (const char *digit = text; *digit >= '0' && *digit <= '9'; ++digit)
        count = count * 10 + (unsigned int)(*digit - '0');
    return count;
}

int main(void)
{
    char byte = 1, choice[16] = "";

    backend = sys(__NR_open, "/dev/amithlon_sg_backend", O_RDWR);
    if (backend < 0)
        fatal("cannot open /dev/amithlon_sg_backend", backend);
    if (sys(__NR_fcntl, CONTROL_FD, F_SETFL, O_NONBLOCK))
        fatal("no control pipe", 0);
    unit_count = units_configured();
    if (unit_count < 1 || unit_count > ASG_UNITS)
        fatal("the module has an impossible number of units", unit_count);
    (void)boot_option_value("amithlon.cd", choice, sizeof(choice));
    take_image = !text_equal(choice, "drive");
    take_real = !text_equal(choice, "image");
    /* A drive that comes back has a node only in a devtmpfs: one is
     * mounted in a mount table of this program's own, which nobody else
     * sees. */
    nodes = !sys(__NR_unshare, 0x00020000 /* CLONE_NEWNS */) &&
            !sys(__NR_mount, 0, "/", 0, MS_REC | MS_PRIVATE, 0) &&
            !sys(__NR_mount, "devtmpfs", NODES, "devtmpfs", MS_NOSUID | MS_NOEXEC, 0);
    if (!nodes)
        print("cdbridge: could not mount a devtmpfs of its own: a drive that goes away will not be taken up again, "
              "nor one plugged in\n");
    uevents = uevents_open();
    if (uevents < 0)
        print("cdbridge: the kernel's announcements of new devices cannot be read (error %ld); /sys is looked "
              "through every second instead while a unit has no drive\n", -uevents);
    /* The drives /cdinit chose, and what each is known by if it goes away. */
    for (unsigned int n = 0; n < unit_count; ++n) {
        struct unit *u = &units[n];
        struct stat node;

        u->number = n;
        u->drive = -1;
        (void)format(u->name, sizeof(u->name), "/dev/sga");
        u->name[7] = (char)('a' + n);
        (void)format(u->drive_path, sizeof(u->drive_path), "/dev/cdunit%u", n);
        if (!sys(__NR_stat, u->drive_path, &node)) {
            drive_describe(u, generic_number(&node));
            print("cdbridge: %s: the drive is %s, %s, known by %s\n", u->name, u->drive_what, u->drive_name,
                  u->drive_id[0] ? u->drive_id : "nothing (no entry in /sys)");
        } else {
            print("cdbridge: %s: no drive yet; the first one plugged in is taken\n", u->name);
        }
    }
    /* Drives that appeared since /cdinit looked, and the ones there
     * without a unit. */
    drives_scan();
    print("cdbridge: ready\n");
    if (sys(__NR_write, READY_FD, &byte, 1) != 1)
        fatal("nobody is waiting for this program", 0);
    (void)sys(__NR_close, READY_FD);

    for (unsigned int quiet = 0;;) {
        struct asg_work work = {0};
        long got = sys(__NR_read, CONTROL_FD, &byte, 1);
        long fetched;
        int busy = 0;

        if (got != -EAGAIN)
            break;      /* a byte, or the other end was closed */
        fetched = sys(__NR_ioctl, backend, ASG_FETCH, &work);
        if (fetched && fetched != -EAGAIN)
            fatal("could not fetch work from the module", fetched);
        if (!fetched) {
            struct unit *u;

            if (work.unit >= unit_count)
                fatal("work for a unit that does not exist", work.unit);
            u = &units[work.unit];
            if (work.op == ASG_OPEN)
                drive_open(u, &work);
            else if (work.op == ASG_COMMAND)
                command_submit(u, &work);
            else if (work.op == ASG_CLOSE)
                drive_close(u);
            else
                fatal("unknown work from the module", work.op);
        }
        for (unsigned int n = 0; n < unit_count; ++n) {
            if (units[n].drive >= 0)
                commands_complete(&units[n]);
            for (unsigned int i = 0; i < ASG_SLOTS; ++i)
                busy |= units[n].commands[i].active;
        }
        drives_check(0);
        if (!fetched || busy)
            quiet = 0;
        else if (quiet < IDLE_AFTER_MS)
            ++quiet;
        sleep_ms(quiet < IDLE_AFTER_MS ? 1 : IDLE_POLL_MS);
    }
    for (unsigned int n = 0; n < unit_count; ++n)
        drive_close(&units[n]);
    (void)sys(__NR_close, backend);
    return 0;
}
