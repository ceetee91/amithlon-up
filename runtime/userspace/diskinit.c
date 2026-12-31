// SPDX-License-Identifier: GPL-2.0-only
/* First program in the initramfs: give the emulator its hard disks.
 *
 * The emulator looks for its disks at fixed paths:
 *
 *   /newdisk/uaefiles/diskfile_haage   the boot disk. In the initramfs this
 *                   is an ordinary file in RAM; if nothing replaces it,
 *                   everything AmigaOS writes to it is lost at power-off.
 *   /newdisk/uaefiles/testhard         a second disk image; the emulator
 *                   probes this name among its "virtual drives".
 *   /dev/hda        a disk the emulator finds the way it found a real IDE
 *                   drive; up to /dev/hdh.
 *
 * There are two ways of putting something there.
 *
 * In the virtual machine of boot.py, QEMU attaches each Amiga disk image as
 * a virtio disk whose serial number says what it is for: "boot", "image" or
 * "ide". For each one a device node is created at the path above, so that
 * the emulator reads and writes the host's image file directly.
 *
 * On a real machine (kernel option amithlon.medium=NAME) the disks are
 * files on the medium the machine was started from: the partition whose
 * name in the GPT partition table is NAME, with a FAT file system, which
 * mkusb.py makes. It is mounted on /medium, and amithlon/boot.hdf and
 * amithlon/work.hdf on it take the place of the first two paths. No other
 * partition of any disk is opened, and nothing is ever written anywhere
 * else, unless the kernel command line names a disk or a partition for the
 * Amiga (amithlon.disk=, see give_disks). docs/REAL_HARDWARE.md describes
 * the medium and that option.
 *
 * With the medium there is also a place to keep a log, which on a real
 * machine is the only record of a start that went wrong: everything the
 * boot stages and the emulator print from here on, and the kernel's
 * messages, go to amithlon/log.txt as well as to the screen (see
 * log_start).
 *
 * A child process stays behind and calls sync() every second, because
 * nothing in AmigaOS tells Linux when to flush and the machine may just be
 * switched off. (When it is switched off with its power button, /session
 * closes the medium properly: session.c.) The next stage, /pciinit, is
 * then started.
 *
 * The medium may also hold amithlon/options.txt, more options for the
 * command line, which are added to it as soon as the medium is mounted
 * (options_file). Then Linux's clock is put right and the kernel is told
 * the time zone, on which the file times of the medium depend
 * (local_clock.h), before anything is written to it.
 */
#include "sys.h"
#include "local_clock.h"
#include "amigadisk.h"
#include "blocks.h"
#include <linux/fcntl.h>
#include <linux/mount.h>
#include <linux/poll.h>

#define S_IFBLK 0060000
#define S_IFCHR 0020000

#define BOOT_DISK "/newdisk/uaefiles/diskfile_haage"
#define SECOND_DISK "/newdisk/uaefiles/testhard"
#define SHARED "/shared"

/* Converts "major:minor" to a device number, or 0. */
static unsigned long parse_device_number(const char *text)
{
    unsigned long major = parse_number(&text), minor;

    if (*text++ != ':') return 0;
    minor = parse_number(&text);
    return device_number(major, minor);
}

/* --- virtio disks, by serial number ------------------------------------------ */

/* The device numbers of the disks that have a role, so that none of them is
 * given to the Amiga a second time under another name (given_disks). */
static unsigned long role_devices[8];
static unsigned int role_count;

static int bind_virtio_disks(void)
{
    static const struct { const char *serial, *path, *message; } roles[] = {
        {"boot", BOOT_DISK, "init: boot disk is persistent\n"},
        {"image", SECOND_DISK, "init: second disk image attached\n"},
        {"ide", "/dev/hda", "init: disk attached as IDE drive hda\n"},
    };
    int bound = 0;

    for (char letter = 'a'; letter <= 'h'; ++letter) {
        char path[64], serial[32], number[32];
        unsigned long device;

        (void)format(path, sizeof(path), "/sys/class/block/vd%s/serial", (char[]){letter, 0});
        if (read_text(path, serial, sizeof(serial)) <= 0)
            continue;
        (void)format(path, sizeof(path), "/sys/class/block/vd%s/dev", (char[]){letter, 0});
        if (read_text(path, number, sizeof(number)) <= 0 || !(device = parse_device_number(number)))
            continue;
        if (text_equal(serial, "shared")) {
            /* A FAT volume for the files that PCGet and PCPut move
             * (amiga/pcfile_x86.c); on a real machine it is a directory of
             * the boot medium, see bind_images. */
            (void)sys(__NR_mkdir, SHARED, 0755);
            if (sys(__NR_mknod, "/shared-device", S_IFBLK | 0600, device) ||
                sys(__NR_mount, "/shared-device", SHARED, "vfat", MS_NOATIME | MS_NODEV | MS_NOSUID | MS_NOEXEC,
                    "flush"))
                print("init: could not mount the disk with the shared files\n");
            else
                print("init: files shared with the Amiga (PCGet, PCPut) are on the disk with the serial "
                      "number \"shared\"\n");
            if (role_count < sizeof(role_devices) / sizeof(role_devices[0]))
                role_devices[role_count++] = device;
            ++bound;
        }
        for (unsigned int i = 0; i < sizeof(roles) / sizeof(roles[0]); ++i) {
            if (!text_equal(serial, roles[i].serial)) continue;
            (void)sys(__NR_unlink, roles[i].path);
            if (sys(__NR_mknod, roles[i].path, S_IFBLK | 0600, device)) {
                print("init: could not create a disk node\n");
                continue;
            }
            print("%s", roles[i].message);
            if (role_count < sizeof(role_devices) / sizeof(role_devices[0]))
                role_devices[role_count++] = device;
            ++bound;
        }
    }
    return bound;
}

/* --- the boot medium ------------------------------------------------------------ */

static char medium_device[32];
static unsigned long medium_number;

/* Looks for a partition with this GPT name, or with this identifier if it
 * is "partuuid=...", among the block devices the kernel knows now. Returns
 * its device number, or 0, and leaves the kernel's name for it in
 * medium_device. The installer (installer.c) names the disk it made by the
 * identifier: a stick in the same machine has the same names.
 */
static unsigned long find_partition(const char *wanted)
{
    const char *by = "partuuid=", *key = "PARTNAME";
    unsigned long prefix = 0;
    struct directory_entry {
        unsigned long inode;
        long offset;
        unsigned short length;
        unsigned char type;
        char name[];
    };
    char entries[4096];
    long directory = sys(__NR_open, "/sys/class/block", O_RDONLY | O_DIRECTORY), size;
    unsigned long found = 0;

    while (by[prefix] && wanted[prefix] == by[prefix])
        ++prefix;
    if (!by[prefix]) {
        key = "PARTUUID";
        wanted += prefix;
    }
    if (directory < 0)
        return 0;
    while (!found && (size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0) {
        for (long position = 0; position < size && !found;) {
            const struct directory_entry *entry = (const void *)(entries + position);
            char path[96], text[512], name[64], major[16], minor[16];
            const char *digits;
            unsigned long a, b;

            position += entry->length;
            if (entry->name[0] == '.')
                continue;
            (void)format(path, sizeof(path), "/sys/class/block/%s/uevent", entry->name);
            if (read_text(path, text, sizeof(text)) <= 0 ||
                !uevent_value(text, key, name, sizeof(name)) ||
                !(by[prefix] ? text_equal(name, wanted) : same_letters(name, wanted)) ||
                !uevent_value(text, "MAJOR", major, sizeof(major)) ||
                !uevent_value(text, "MINOR", minor, sizeof(minor)))
                continue;
            digits = major;
            a = parse_number(&digits);
            digits = minor;
            b = parse_number(&digits);
            found = device_number(a, b);
            (void)format(medium_device, sizeof(medium_device), "%s", entry->name);
        }
    }
    (void)sys(__NR_close, directory);
    return found;
}

/* Makes the emulator's path a link to a file on the medium, if it is there. */
static int use_image(const char *file, const char *path, const char *what)
{
    long fd = sys(__NR_open, file, O_RDWR);

    if (fd < 0)
        return 0;
    (void)sys(__NR_close, fd);
    (void)sys(__NR_unlink, path);
    if (sys(__NR_symlink, file, path)) {
        print("init: could not put %s in place\n", file);
        return 0;
    }
    print("init: %s is %s\n", what, file + sizeof("/medium/") - 1);
    return 1;
}

/* The firmware files that are one file under several names. Linux's
 * firmware collection has links: every NVIDIA chip from GA102 on asks for
 * its own nvidia/CHIP/gsp/gsp-570.144.bin, and they are all the same 52 MB
 * file; many of amdgpu's are links too. FAT has no links, so mkusb.py puts
 * each file on the medium once and lists the other names in
 * amithlon/firmware/links.txt, "NAME FILE" a line, both under that
 * directory. Here each NAME becomes a link in /lib/firmware to the FILE on
 * the medium: the kernel looks there after firmware_class.path, where the
 * name is not (drivers/base/firmware_loader/main.c, fw_path).
 */
static void firmware_links(void)
{
    static char text[262144];
    char path[256], target[256];
    unsigned int made = 0, failed = 0;
    long length = read_text("/medium/amithlon/firmware/links.txt", text, sizeof(text));

    if (length <= 0)
        return;
    for (char *line = text; *line;) {
        char *end = line, *name = line, *file;

        while (*end && *end != '\n')
            ++end;
        if (*end)
            *end++ = 0;
        for (file = name; *file && *file != ' '; ++file) {}
        if (*name == '#' || !*file) {
            line = end;
            continue;
        }
        *file++ = 0;
        for (char *cut = file; *cut; ++cut)
            if (*cut == '\r')
                *cut = 0;
        (void)format(path, sizeof(path), "/lib/firmware/%s", name);
        (void)format(target, sizeof(target), "/medium/amithlon/firmware/%s", file);
        /* The directories of the name, one after the other. */
        for (char *slash = path + 1; *slash; ++slash)
            if (*slash == '/') {
                *slash = 0;
                (void)sys(__NR_mkdir, path, 0755);
                *slash = '/';
            }
        if (sys(__NR_symlink, target, path) == 0)
            ++made;
        else
            ++failed;
        line = end;
    }
    print("init: %u firmware files of the medium under a second name (amithlon/firmware/links.txt)%s\n", made,
          failed ? ", some could not be made" : "");
}

static int medium_read_only;

#define DISC "/disc"
#define DISC_TOP DISC "/PCBOOT"  /* where on it everything of ours is (mkgrub.py, CD_TOP) */

/* The install medium (mkiso.py): a CD, or the same image on a USB stick or
 * disk. It is found by a file on it, PCBOOT/amithlon/media-ID: of every CD-ROM
 * drive, and of every whole disk that has the signature of a CD's file
 * system, the first is mounted, for reading only, and looked at. Other
 * disks are not mounted; of those, one block is read.
 */
static int mount_disc(const char *ident, unsigned long seconds)
{
    static const char *const drivers[] = {"/cd-cdrom.ko", "/cd-sr_mod.ko", "/cd-sg.ko"};
    char file[96];

    for (unsigned int i = 0; i < sizeof(drivers) / sizeof(drivers[0]); ++i)
        (void)load_module(drivers[i], "");      /* /cdinit finds them loaded */
    (void)format(file, sizeof(file), DISC_TOP "/amithlon/media-%s", ident);
    (void)sys(__NR_mkdir, DISC, 0755);
    for (unsigned long tenth = 0; tenth < seconds * 10; tenth += 5) {
        struct directory_entry {
            unsigned long inode;
            long offset;
            unsigned short length;
            unsigned char type;
            char name[];
        };
        char entries[4096];
        long directory = sys(__NR_open, "/sys/class/block", O_RDONLY | O_DIRECTORY), size;

        while (directory >= 0 && (size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0) {
            for (long position = 0; position < size;) {
                const struct directory_entry *entry = (const void *)(entries + position);
                char path[96], text[512], major[16], minor[16], mark[5];
                const char *digits;
                unsigned long a;
                long fd;

                position += entry->length;
                if (entry->name[0] == '.' || (entry->name[0] == 'l' && entry->name[1] == 'o') ||
                    (entry->name[0] == 'r' && entry->name[1] == 'a'))
                    continue;           /* loop and ram devices */
                (void)format(path, sizeof(path), "/sys/class/block/%s/uevent", entry->name);
                if (read_text(path, text, sizeof(text)) <= 0 || uevent_value(text, "PARTN", major, sizeof(major)) ||
                    !uevent_value(text, "MAJOR", major, sizeof(major)) ||
                    !uevent_value(text, "MINOR", minor, sizeof(minor)))
                    continue;
                digits = major;
                a = parse_number(&digits);
                digits = minor;
                medium_number = device_number(a, parse_number(&digits));
                (void)sys(__NR_unlink, "/medium-device");
                if (sys(__NR_mknod, "/medium-device", S_IFBLK | 0600, medium_number))
                    continue;
                /* O_NONBLOCK: a drive without a disc is opened too, and then not read. */
                fd = sys(__NR_open, "/medium-device", O_RDONLY | O_NONBLOCK);
                mark[0] = 0;
                if (fd >= 0) {
                    (void)sys(__NR_pread64, fd, mark, sizeof(mark), 32769);
                    (void)sys(__NR_close, fd);
                }
                if (mark[0] != 'C' || mark[1] != 'D' || mark[2] != '0' || mark[3] != '0' || mark[4] != '1' ||
                    sys(__NR_mount, "/medium-device", DISC, "iso9660",
                        MS_RDONLY | MS_NODEV | MS_NOSUID | MS_NOEXEC, ""))
                    continue;
                if (sys(__NR_access, file, 0) == 0 &&
                    sys(__NR_mount, DISC_TOP, "/medium", 0, MS_BIND, 0) == 0) {
                    (void)format(medium_device, sizeof(medium_device), "%s", entry->name);
                    (void)sys(__NR_close, directory);
                    medium_read_only = 1;
                    /* On a stick the image is a disk; /cdinit makes a CD-ROM
                     * drive of it, through this node, for CD0:. */
                    if (entry->name[0] != 's' || entry->name[1] != 'r')
                        (void)sys(__NR_mknod, "/medium-disc", S_IFBLK | 0400, medium_number);
                    return 1;
                }
                (void)sys(__NR_umount2, DISC, 0);
            }
        }
        if (directory >= 0)
            (void)sys(__NR_close, directory);
        if (tenth == 20)
            print("init: waiting for the CD, or the stick with its image\n");
        sleep_ms(500);
    }
    medium_number = 0;
    print("init: the medium this system was started from (%s) was not found; nothing will be kept\n", ident);
    return 0;
}

/* Waits for the medium and mounts it. Returns 1 if it is mounted.
 */
static int mount_medium(const char *name)
{
    unsigned long device = 0, seconds = boot_option_number("amithlon.medium_wait", 30);
    long result;

    if (name[0] == 'i' && name[1] == 's' && name[2] == 'o' && name[3] == ':')
        return mount_disc(name + 4, seconds);

    /* A USB stick is found a second or more after the kernel has started. */
    for (unsigned long tenth = 0; tenth < seconds * 10 && !device; ++tenth) {
        device = find_partition(name);
        if (!device) {
            if (tenth == 20)
                print("init: waiting for the partition named %s\n", name);
            sleep_ms(100);
        }
    }
    if (!device) {
        print("init: no partition named %s was found; the Amiga's boot disk is the copy in memory "
              "and nothing will be kept\n", name);
        return 0;
    }
    medium_number = device;
    if (sys(__NR_mknod, "/medium-device", S_IFBLK | 0600, device)) {
        print("init: could not create a node for the boot medium\n");
        return 0;
    }
    /* "flush" makes the FAT driver write early; the sync() below does the rest. */
    result = sys(__NR_mount, "/medium-device", "/medium", "vfat", MS_NOATIME | MS_NODEV | MS_NOSUID | MS_NOEXEC,
                 "flush");
    if (result) {
        print("init: could not mount the boot medium (error %ld); nothing will be kept\n", -result);
        return 0;
    }
    return 1;
}

/* Puts the disk images of the medium where the emulator looks for disks. */
static void bind_images(void)
{
    print("init: the boot medium is %s, mounted on /medium%s\n", medium_device,
          medium_read_only ? ", for reading only: what the Amiga writes to its boot disk is lost at the end" : "");
    if (medium_read_only)
        return;
    if (!use_image("/medium/amithlon/boot.hdf", BOOT_DISK, "the Amiga boot disk"))
        print("init: no amithlon/boot.hdf on the medium; the boot disk is the copy in memory\n");
    (void)use_image("/medium/amithlon/work.hdf", SECOND_DISK, "the second Amiga disk");
    /* The directory whose files the Amiga's PCGet and PCPut read and write
     * (amiga/pcfile_x86.c). A link, not a second mount of the medium, which
     * would keep it from being closed at power-off. */
    (void)sys(__NR_mkdir, "/medium/amithlon/shared", 0755);
    if (sys(__NR_symlink, "/medium/amithlon/shared", SHARED) == 0)
        print("init: files shared with the Amiga (PCGet, PCPut) are in amithlon/shared on the medium\n");
}

/* --- more options from a file on the medium -------------------------------------- */

#define OPTIONS_FILE "/medium/amithlon/options.txt"
#define OPTIONS_LINE "/cmdline"
#define LINE_SIZE 2048          /* the kernel's COMMAND_LINE_SIZE, and boot_option_value's buffer */
#define TEXT_SIZE 16384         /* the file, with its comments */

static char options_added[LINE_SIZE];
static int options_dropped, options_failed;

/* amithlon/options.txt on the medium: options for every start, in a plain
 * text file that any computer can edit (mkusb.py writes it, with comments
 * that say how). Its options are put behind the kernel's, so that where one
 * is given twice the file's counts, as boot_option_value has it, and the
 * whole line is put over /proc/cmdline with a bind mount. So every later
 * stage, and the emulator, which reads /proc/cmdline itself, find them
 * there without being told. What the kernel has acted on is the line it
 * was started with: its own options (acpi_backlight=, i8042.*, video=,
 * ...) cannot come from here, nor can amithlon.medium=, which is needed
 * to find this file. Lines that begin with # are comments.
 * amithlon.options=off (the "careful" menu entry) leaves the file alone.
 */
static void options_file(void)
{
    char text[TEXT_SIZE], line[LINE_SIZE + 1];
    long length = 0, kernel, used, fd, got;
    int dropped = 0;

    if (boot_option("amithlon.options=off"))
        return;
    fd = sys(__NR_open, OPTIONS_FILE, O_RDONLY);
    if (fd < 0)
        return;
    while (length < (long)sizeof(text) - 1 &&
           (got = sys(__NR_read, fd, text + length, sizeof(text) - 1 - (unsigned long)length)) > 0)
        length += got;
    if (length == (long)sizeof(text) - 1) {
        char rest;

        if (sys(__NR_read, fd, &rest, 1) > 0) {
            /* Too long: up to its last whole line. */
            dropped = 1;
            while (length && text[length - 1] != '\n')
                --length;
        }
    }
    (void)sys(__NR_close, fd);
    kernel = used = read_text("/proc/cmdline", line, sizeof(line));
    if (length <= 0 || used < 0)
        return;
    /* Word by word, one space before each; the line with its newline must
     * stay within what boot_option_value reads. */
    for (long at = 0; at < length;) {
        long end = at;

        while (end < length && text[end] != '\n')
            ++end;
        while (at < end && (text[at] == ' ' || text[at] == '\t' || text[at] == '\r'))
            ++at;
        if (at < end && text[at] == '#')
            at = end;
        while (at < end) {
            long word = at;

            while (at < end && text[at] != ' ' && text[at] != '\t' && text[at] != '\r')
                ++at;
            if (used + 1 + (at - word) > LINE_SIZE - 2) {
                dropped = 1;
                at = end = length;
                break;
            }
            if (used)
                line[used++] = ' ';
            while (word < at)
                line[used++] = text[word++];
            while (at < end && (text[at] == ' ' || text[at] == '\t' || text[at] == '\r'))
                ++at;
        }
        at = end + 1;
    }
    options_dropped = dropped;
    if (used == kernel)
        return;
    line[used] = '\n';
    fd = sys(__NR_open, OPTIONS_LINE, O_WRONLY | O_CREAT | O_TRUNC, 0444);
    options_failed = fd < 0 || sys(__NR_write, fd, line, used + 1) != used + 1 ||
                     sys(__NR_mount, OPTIONS_LINE, "/proc/cmdline", 0, MS_BIND, 0) != 0;
    if (fd >= 0)
        (void)sys(__NR_close, fd);
    line[used] = 0;
    for (long at = kernel + (kernel > 0), n = 0; at <= used; ++at)
        options_added[n++] = line[at];
}

/* Once the log is open: what options_file did. */
static void options_report(void)
{
    /* In pieces that print() takes. */
    for (const char *at = options_added; *at;) {
        char piece[161];
        unsigned long n = 0;

        while (n < sizeof(piece) - 1 && *at)
            piece[n++] = *at++;
        piece[n] = 0;
        print("init: options from amithlon/options.txt: %s\n", piece);
    }
    if (options_dropped)
        print("init: amithlon/options.txt has more than fits on a command line of %d characters; the "
              "rest is left out\n", LINE_SIZE - 2);
    if (options_added[0] && options_failed)
        print("init: could not put the options of amithlon/options.txt on the command line; they are "
              "left out\n");
}

/* --- disks of the machine, for the Amiga ------------------------------------------- */

/* No disk of the machine reaches the emulator unless the kernel command
 * line names it:
 *
 *   amithlon.disk=ITEM[,ITEM...]     ITEM is one of, with ":ro" behind it
 *                                    for a disk the Amiga may only read:
 *       serial=S      the whole disk with this serial number
 *       wwid=W        the whole disk with this world-wide identifier
 *       partuuid=U    the partition with this identifier in its disk's
 *                     partition table
 *       partlabel=N   the partition with this name in a GPT partition table
 *   amithlon.disk_overwrite=VALUE[,VALUE...]
 *                     the S, W, U or N of an item that names something that
 *                     carries another system's data, to say that it is
 *                     meant all the same (see refusal())
 *   amithlon.disk_wait=SECONDS       how long to wait for the named disks
 *                                    (default 10; a disk on USB takes one
 *                                    or two)
 *
 * An underscore in S, W or N stands for itself or for a space, which the
 * command line cannot carry. What the kernel calls the disk (sda, nvme0n1)
 * is not accepted: that changes with what is plugged in.
 *
 * Everything is looked up in /sys, as the boot medium is: there is no udev
 * here. An item is refused, with the reason in the log, when
 *
 *   - it is not there after the wait, or names more than one thing;
 *   - it is the boot medium, the disk the boot medium is on, mounted, has a
 *     partition that is mounted, or is a disk that already has a role;
 *   - it, or the disk around it or a partition inside it, is named by
 *     another item as well;
 *   - its blocks are not of 512 bytes, or it has no size (an empty card
 *     reader);
 *   - it carries something other than what the Amiga is expected to be
 *     given, and no amithlon.disk_overwrite= names it (not asked of ":ro").
 *     Given without that: a whole disk with an Amiga partition table (RDB)
 *     and no PC partition, or with nothing at all (zeros); a partition with
 *     an RDB, with nothing, or with a FAT file system, unless it is an EFI
 *     system partition.
 *
 * What passes gets a node under the name of an IDE disk, /dev/hda to
 * /dev/hdh, in the order of the items, which is the only place the emulator
 * will find it. A partition is given as if it were a whole disk: the
 * emulator then knows nothing of the disk around it, and nothing on the
 * Amiga can reach past the partition's end. A ":ro" disk is made read-only
 * in the kernel (BLKROSET), and the supervisor opens it for reading only in
 * the emulator's name (supervisor/disks.h), which reads /amiga-disks, the
 * list written here.
 *
 * To describe a named disk its first 68 kB are read. Nothing is written
 * by this program, ever, and no disk that is not named is opened.
 */
#define GIVEN_MAX 8             /* /dev/hda to /dev/hdh */

struct wanted {
    char kind;                  /* 's'erial, 'w'wid, part'u'uid, part'l'abel */
    char value[72];
    int read_only, confirmed;
    int matches;
    struct block found;
};

/* Is "wanted", from the command line, this text? An underscore there also
 * stands for a space; with "any_case", letters match in either case.
 */
static int same_text(const char *wanted, const char *text, int any_case)
{
    for (;; ++wanted, ++text) {
        char a = *wanted, b = *text;

        if (any_case && a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (any_case && b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (a != b && !(a == '_' && b == ' '))
            return 0;
        if (!a)
            return 1;
    }
}

/* The names of the machine, as its firmware gives them (DMI), and of its
 * processor: in the log, and in the file /machine, one to a line (maker,
 * model, version, processor), for C:Speed (amiga/speed.s and pcfile_x86.c)
 * to put in the file it saves. The emulator could not read them itself:
 * by then /sys is no longer mounted, and its /proc/cpuinfo is the Amithlon
 * module's, which has no processor name (core_init.c).
 */
static void machine_report(void)
{
    char vendor[64], product[64], version[64], processor[80] = "", cpuinfo[4096], text[320];
    unsigned int length;
    long fd;

    if (read_text("/sys/class/dmi/id/sys_vendor", vendor, sizeof(vendor)) < 0)
        vendor[0] = 0;
    if (read_text("/sys/class/dmi/id/product_name", product, sizeof(product)) < 0)
        product[0] = 0;
    if (read_text("/sys/class/dmi/id/product_version", version, sizeof(version)) < 0)
        version[0] = 0;
    tidy(vendor);
    tidy(product);
    tidy(version);
    if (read_text("/proc/cpuinfo", cpuinfo, sizeof(cpuinfo)) > 0)
        for (const char *line = cpuinfo; *line;) {
            if (text_starts(line, "model name")) {
                unsigned int i = 0;

                while (*line && *line != ':' && *line != '\n')
                    ++line;
                if (*line == ':')
                    ++line;
                while (*line && *line != '\n' && i + 1 < sizeof(processor))
                    processor[i++] = *line++;
                processor[i] = 0;
                break;
            }
            while (*line && *line != '\n')
                ++line;
            if (*line)
                ++line;
        }
    tidy(processor);
    print("init: machine %s%s%s%s%s%s, processor %s\n", vendor[0] ? vendor : "(no maker)", product[0] ? " " : "",
          product, version[0] ? " (version " : "", version, version[0] ? ")" : "",
          processor[0] ? processor : "(no name)");
    length = format(text, sizeof(text), "%s\n%s\n%s\n%s\n", vendor, product, version, processor);
    fd = sys(__NR_open, "/machine", O_WRONLY | O_CREAT | O_TRUNC, 0444);
    if (fd >= 0) {
        (void)sys(__NR_write, fd, text, length);
        (void)sys(__NR_close, fd);
    }
}

static int matches(const struct wanted *wanted, const struct block *block)
{
    char found[3][64], text[96];

    switch (wanted->kind) {
    case 's':
        if (block->partition)
            return 0;
        for (unsigned int i = serials(block->name, found); i; --i)
            if (same_text(wanted->value, found[i - 1], 0))
                return 1;
        return 0;
    case 'w':
        wwid(block->name, text, sizeof(text));
        return !block->partition && text[0] && same_text(wanted->value, text, 0);
    case 'u':
        return block->partition && block->uuid[0] && same_text(wanted->value, block->uuid, 1);
    default:
        return block->partition && block->label[0] && same_text(wanted->value, block->label, 0);
    }
}

/* Is this partition an EFI system partition? Read from the partition table
 * of its disk: a FAT file system that must not be handed over by accident,
 * because every PC starts from one. -1 if the table cannot be read.
 */
static int efi_system_partition(const struct block *partition)
{
    static const unsigned char efi[16] = {0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11,
                                          0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b};
    unsigned char sectors[1024], kind[16];
    const struct block *disk = 0;
    unsigned long first = 0, size;
    long fd, got = 0;
    int result = -1;

    for (unsigned int i = 0; i < block_count; ++i)
        if (!blocks[i].partition && text_equal(blocks[i].name, partition->disk))
            disk = &blocks[i];
    (void)sys(__NR_unlink, "/disk-probe");
    if (!disk || sys(__NR_mknod, "/disk-probe", S_IFBLK | 0600, disk->device))
        return -1;
    fd = sys(__NR_open, "/disk-probe", O_RDONLY);
    (void)sys(__NR_unlink, "/disk-probe");
    if (fd < 0)
        return -1;
    if (sys(__NR_pread64, fd, sectors, sizeof(sectors), 0) == (long)sizeof(sectors)) {
        if (same_bytes(sectors + 512, "EFI PART", 8)) {
            for (unsigned int i = 0; i < 8; ++i)
                first |= (unsigned long)sectors[512 + 72 + i] << (8 * i);
            size = sectors[512 + 84] | (unsigned long)sectors[512 + 85] << 8;
            if (size >= 128 && size <= 4096 && first < 1UL << 40)
                got = sys(__NR_pread64, fd, kind, sizeof(kind),
                          first * 512 + (partition->partition - 1) * size);
            if (got == (long)sizeof(kind))
                result = same_bytes(kind, efi, sizeof(efi));
        } else if (sectors[510] == 0x55 && sectors[511] == 0xaa && partition->partition <= 4) {
            result = sectors[446 + 16 * (partition->partition - 1) + 4] == 0xef;
        } else if (sectors[510] == 0x55 && sectors[511] == 0xaa) {
            result = 0;         /* a logical drive of an MBR is never one */
        }
    }
    (void)sys(__NR_close, fd);
    return result;
}

/* The list of every disk the kernel has found, for the log: this is where
 * the names for amithlon.disk= are taken from.
 */
static void list_disks(unsigned long medium)
{
    unsigned int disks = 0;

    for (unsigned int i = 0; i < block_count; ++i) {
        const struct block *block = &blocks[i];
        char found[3][64], text[96], size[24];
        unsigned int count;

        if (block->partition)
            continue;
        if (!disks++)
            print("init: the disks of this machine. None is given to the Amiga unless amithlon.disk= names it:\n");
        model(block->name, text, sizeof(text));
        size_text(block->sectors, size, sizeof(size));
        count = serials(block->name, found);
        print("init:   %s: %s, %s%s%s%s%s\n", block->name, text, size, count ? ", serial=" : ", no serial number",
              count ? found[0] : "", count > 1 ? " or serial=" : "", count > 1 ? found[1] : "");
        wwid(block->name, text, sizeof(text));
        if (text[0])
            print("init:     wwid=%s\n", text);
        for (unsigned int j = 0; j < block_count; ++j) {
            const struct block *part = &blocks[j];

            if (!part->partition || !text_equal(part->disk, block->name))
                continue;
            size_text(part->sectors, size, sizeof(size));
            print("init:     %s: %s%s%s%s%s%s\n", part->name, size, part->uuid[0] ? ", partuuid=" : "",
                  part->uuid, part->label[0] ? ", partlabel=" : "", part->label,
                  part->device == medium ? " (the boot medium)" : "");
        }
    }
}

/* Should this item, whose start is in "probe", be handed over? Returns
 * null, or why not. "what" receives the description of what it carries.
 */
static const char *refusal(const struct wanted *wanted, char *what, unsigned int size)
{
    const struct block *block = &wanted->found;
    char kind = contents(what, size);
    unsigned int parts = 0;

    for (unsigned int i = 0; i < block_count; ++i)
        parts += blocks[i].partition && text_equal(blocks[i].disk, block->name);
    if (wanted->read_only || wanted->confirmed)
        return 0;
    if (!block->partition) {
        if (parts)
            return "it has partitions of a PC";
        return kind == 'a' || kind == 'z' ? 0 : "that is not an Amiga disk and not an empty one";
    }
    if (kind == 'f') {
        int efi = efi_system_partition(block);

        return efi > 0 ? "it is an EFI system partition, which a PC starts from" :
               efi < 0 ? "the partition table of its disk could not be read to see what kind it is" : 0;
    }
    return kind == 'a' || kind == 'z' ? 0 : "that is not an Amiga disk, not FAT and not empty";
}

/* Hands the disks named on the kernel command line to the emulator.
 * "medium" is the device number of the boot medium, or 0. Returns how many
 * were handed over.
 */
static unsigned long given_devices[GIVEN_MAX];

static int give_disks(unsigned long medium)
{
    static struct wanted wanted[GIVEN_MAX];
    static char option[512], confirm[512], list[GIVEN_MAX * 40];
    unsigned int count = 0, given = 0, used = 0;
    unsigned long seconds = boot_option_number("amithlon.disk_wait", 10);
    int asked = boot_option_value("amithlon.disk", option, sizeof(option)) && option[0];
    char letter = 'a';

    if (!boot_option_value("amithlon.disk_overwrite", confirm, sizeof(confirm)))
        confirm[0] = 0;
    for (char *item = option; asked && *item;) {
        static const struct { const char *key; char kind; } keys[] = {
            {"serial=", 's'}, {"wwid=", 'w'}, {"partuuid=", 'u'}, {"partlabel=", 'l'}};
        struct wanted *w = &wanted[count];
        char *end = item, *next;
        unsigned int length;

        while (*end && *end != ',') ++end;
        next = *end ? end + 1 : end;
        *end = 0;
        length = text_length(item);
        memset(w, 0, sizeof(*w));
        if (length > 3 && text_equal(item + length - 3, ":ro")) {
            w->read_only = 1;
            item[length - 3] = 0;
        }
        for (unsigned int k = 0; k < sizeof(keys) / sizeof(keys[0]); ++k) {
            if (text_starts(item, keys[k].key) && item[text_length(keys[k].key)] &&
                text_length(item + text_length(keys[k].key)) < sizeof(w->value)) {
                w->kind = keys[k].kind;
                (void)format(w->value, sizeof(w->value), "%s", item + text_length(keys[k].key));
            }
        }
        if (!w->kind)
            print("init: amithlon.disk: \"%s\" is not understood and is ignored; it must be serial=, "
                  "wwid=, partuuid= or partlabel=, with :ro for read-only\n", item);
        else
            ++count;
        if (count == GIVEN_MAX) {
            if (*next)
                print("init: amithlon.disk: more than %d disks; \"%s\" is ignored\n", GIVEN_MAX, next);
            break;
        }
        item = next;
    }
    for (unsigned int i = 0; i < count; ++i) {
        for (const char *value = confirm; *value;) {
            const char *end = value;
            unsigned int length = text_length(wanted[i].value);

            while (*end && *end != ',') ++end;
            if ((unsigned int)(end - value) == length && same_bytes(value, wanted[i].value, length))
                wanted[i].confirmed = 1;
            value = *end ? end + 1 : end;
        }
    }

    /* Wait until everything named is there, and then half a second more,
     * looking again: a second disk that answers to the same name may come
     * a moment later. */
    for (unsigned long tenth = 0, complete = 0;; ++tenth) {
        unsigned int missing = 0;

        scan_blocks();
        for (unsigned int i = 0; i < count; ++i) {
            wanted[i].matches = 0;
            for (unsigned int j = 0; j < block_count; ++j) {
                if (matches(&wanted[i], &blocks[j])) {
                    wanted[i].found = blocks[j];
                    ++wanted[i].matches;
                }
            }
            missing += !wanted[i].matches;
        }
        complete = missing ? 0 : complete + 1;
        if (!count || complete > 5 || (missing && tenth >= seconds * 10))
            break;
        if (missing && tenth == 20)
            print("init: waiting for the disks that amithlon.disk= names\n");
        sleep_ms(100);
    }
    if (asked || medium)
        list_disks(medium);

    for (unsigned int i = 0; i < count; ++i) {
        static const char *const kinds[] = {"serial", "wwid", "partuuid", "partlabel"};
        struct wanted *w = &wanted[i];
        const struct block *block = &w->found;
        const char *key = kinds[w->kind == 's' ? 0 : w->kind == 'w' ? 1 : w->kind == 'u' ? 2 : 3];
        const char *why = 0;
        char what[128], text[96], size[24], path[16];
        unsigned int block_size = 0;
        long length;

        while (letter <= 'h') {
            (void)format(path, sizeof(path), "/dev/hd%s", (char[]){letter, 0});
            if (sys(__NR_access, path, 0))
                break;
            ++letter;           /* a disk with the role "ide" has this name */
        }
        if (!w->matches) {
            print("init: amithlon.disk: nothing with %s=%s was found in %lu seconds; the Amiga starts "
                  "without it\n", key, w->value, seconds);
            continue;
        }
        if (w->matches > 1) {
            print("init: amithlon.disk: %s=%s names %d things, the last of them %s. NOT given to the "
                  "Amiga: name it another way\n", key, w->value, w->matches, block->name);
            continue;
        }
        if (block->partition)
            model(block->disk, text, sizeof(text));
        else
            model(block->name, text, sizeof(text));
        size_text(block->sectors, size, sizeof(size));
        print("init: amithlon.disk: %s=%s is %s, %s%s (%s), %s\n", key, w->value, block->name,
              block->partition ? "a partition of " : "the whole disk", block->partition ? block->disk : "",
              text, size);

        if (letter > 'h')
            why = "the eight names the emulator has for such disks are taken";
        for (unsigned int j = 0; j < role_count; ++j)
            if (role_devices[j] == block->device)
                why = "it is one of the Amiga's disks already";
        for (unsigned int j = 0; j < block_count && !why; ++j) {
            const struct block *other = &blocks[j];
            int inside = other->partition && text_equal(other->disk, block->name);

            if ((other->device == block->device || inside) && mounted(other))
                why = "it is mounted, or a partition of it is";
            if (medium && (other->device == block->device || inside) && other->device == medium)
                why = "it is the boot medium, or the disk the boot medium is on";
        }
        for (unsigned int k = 0; k < count && !why; ++k) {
            const struct block *other = &wanted[k].found;

            if (k != i && wanted[k].matches == 1 &&
                ((other->device == block->device && k < i) ||
                 (other->partition && !block->partition && text_equal(other->disk, block->name)) ||
                 (block->partition && !other->partition && text_equal(other->name, block->disk))))
                why = "another item of amithlon.disk= names it too, or the disk around it, or a "
                      "partition of it";
        }
        if (!why && !block->sectors)
            why = "it has no size (a card reader without a card?)";
        if (why) {
            print("init:   NOT given to the Amiga: %s\n", why);
            continue;
        }
        length = probe_read(block->device, &block_size, 0);
        if (length < 0) {
            print("init:   NOT given to the Amiga: it could not be read (error %ld)\n", -length);
            continue;
        }
        if (block_size != 512) {
            print("init:   NOT given to the Amiga: its blocks are of %u bytes, and only disks with "
                  "blocks of 512 bytes have been tried\n", block_size);
            continue;
        }
        why = refusal(w, what, sizeof(what));
        if (why) {
            print("init:   it carries %s. NOT given to the Amiga: %s\n", what, why);
            print("init:   If the Amiga is to have it all the same, and may overwrite what is on it, add "
                  "amithlon.disk_overwrite=%s; to let it only read, put :ro behind the name\n", w->value);
            continue;
        }
        if (w->read_only && probe_read(block->device, 0, 1) < 0) {
            print("init:   NOT given to the Amiga: it could not be made read-only\n");
            continue;
        }
        if (sys(__NR_mknod, path, S_IFBLK | 0600, block->device)) {
            print("init:   NOT given to the Amiga: could not create %s\n", path);
            continue;
        }
        print("init:   it carries %s%s\n", what,
              w->confirmed ? "; amithlon.disk_overwrite= says the Amiga may have it" : "");
        print("init:   given to the Amiga as %s, %s\n", path,
              w->read_only ? "to read only" : "to read and to write");
        used += format(list + used, (unsigned int)sizeof(list) - used, "hd%s %s %s\n", (char[]){letter, 0},
                       w->read_only ? "ro" : "rw", block->name);
        given_devices[given] = block->device;
        ++letter;
        ++given;
    }
    if (given) {
        long fd = sys(__NR_open, "/amiga-disks", O_WRONLY | O_CREAT | O_TRUNC, 0444);

        if (fd >= 0) {
            (void)sys(__NR_write, fd, list, used);
            (void)sys(__NR_close, fd);
        }
    }
    return (int)given;
}

/* amithlon.boot= says what the Amiga starts from when a disk of the machine
 * was given to it: "live", the small Workbench of the CD, whose disk is
 * there in any case unless this takes it away; "disk", the machine's disk
 * alone; "auto", which the installer writes, that disk as soon as there is
 * an AmigaOS on it, and the Workbench until then. This is the change from
 * the large to the small RAM disk that Amithlon's owner made by hand after
 * the installation (docs/OS39_INSTALL.md). Without the option, and where
 * auto cannot tell, both disks are there and the higher boot priority
 * wins, as ever.
 */
static int read_given(void *context, unsigned long block, unsigned int count, void *buffer)
{
    return sys(__NR_pread64, *(long *)context, buffer, count * 512UL, block * 512) != (long)(count * 512UL);
}

static void choose_boot_disk(int given)
{
    char choice[16] = "", name[32] = "";
    int system = AMIGA_NONE;

    /* amithlon.live is the boot menu's entry for once: it counts even if
     * options.txt has another amithlon.boot=. */
    if (!boot_option_value("amithlon.boot", choice, sizeof(choice)) || text_equal(choice, "live") ||
        boot_option("amithlon.live"))
        return;
    for (int i = 0; i < given && system != AMIGA_SYSTEM; ++i) {
        unsigned long size = 0;
        long fd;

        (void)sys(__NR_unlink, "/disk-probe");
        if (sys(__NR_mknod, "/disk-probe", S_IFBLK | 0600, given_devices[i]))
            continue;
        fd = sys(__NR_open, "/disk-probe", O_RDONLY);
        (void)sys(__NR_unlink, "/disk-probe");
        if (fd < 0)
            continue;
        if (sys(__NR_ioctl, fd, 0x80081272 /* BLKGETSIZE64 */, &size) == 0) {
            int found = amiga_system(read_given, &fd, size / 512, name);

            if (found > system)
                system = found;
        }
        (void)sys(__NR_close, fd);
    }
    if (given && (text_equal(choice, "disk") || (text_equal(choice, "auto") && system == AMIGA_SYSTEM))) {
        (void)sys(__NR_unlink, BOOT_DISK);
        if (system == AMIGA_SYSTEM)
            print("init: the Amiga starts from the machine's disk: %s: has an AmigaOS\n", name);
        else
            print("init: the Amiga starts from the machine's disk (amithlon.boot=disk)\n");
    } else {
        print("init: the Amiga starts the CD's small Workbench, unless a disk with a higher boot priority is there: "
              "%s\n", !given ? "it was given no disk of the machine" : system == AMIGA_UNKNOWN ?
              "the file system of the bootable partition is one that is not known here" :
              "no bootable partition has an AmigaOS (S/Startup-Sequence)");
    }
}

/* --- the log ---------------------------------------------------------------------- */

static void write_all(long fd, const char *text, unsigned long length)
{
    while (fd >= 0 && length) {
        long written = sys(__NR_write, fd, text, length);

        if (written <= 0)
            return;
        text += written;
        length -= (unsigned long)written;
    }
}

/* The log writer: a process that copies what arrives on "source" to the
 * screen, to the first serial port if the machine has one, and to the log
 * file; and the kernel's messages, which the console shows by itself, to
 * the log file only. Does not return.
 *
 * What the programs print arrives in pieces that need not end with a
 * line, and a kernel message can come between two of them. So the file
 * gets the programs' text a whole line at a time, and the start of a line
 * waits for the rest; a kernel message goes in before it, not into the
 * middle of it (seen 2026-10-19: "soundinit: card 0: Front Playback
 * Vol[0.000] Command line: ..."). A start of a line that has waited a
 * second, or that fills the buffer, is written as it is.
 */
__attribute__((noreturn))
static void log_writer(long source, long screen, long file)
{
    /* The nodes are outside /dev so that the emulator does not find them. */
    long serial = sys(__NR_open, "/log-serial", O_WRONLY | O_NOCTTY | O_NONBLOCK);
    long kernel = sys(__NR_open, "/log-kmsg", O_RDONLY | O_NONBLOCK);
    struct pollfd wait[2] = {{(int)source, POLLIN, 0}, {(int)kernel, POLLIN, 0}};
    static char text[4096], line[4200], held[8192];
    unsigned long kept = 0;

    for (;;) {
        long length, ready = sys(__NR_poll, wait, kernel >= 0 ? 2 : 1, kept ? 1000 : -1);

        if (ready < 0)
            continue;
        if (ready == 0) {
            write_all(file, held, kept);
            kept = 0;
            continue;
        }
        if (wait[0].revents) {
            length = sys(__NR_read, source, text, sizeof(text));
            if (length > 0) {
                unsigned long whole;

                write_all(screen, text, (unsigned long)length);
                write_all(serial, text, (unsigned long)length);
                if (kept + (unsigned long)length > sizeof(held)) {
                    write_all(file, held, kept);
                    kept = 0;
                }
                for (long at = 0; at < length; ++at)
                    held[kept++] = text[at];
                for (whole = kept; whole && held[whole - 1] != '\n'; --whole) {}
                write_all(file, held, whole);
                for (unsigned long at = whole; at < kept; ++at)
                    held[at - whole] = held[at];
                kept -= whole;
            } else if (length != -EINTR && length != -EAGAIN) {
                /* Every program that could print has gone. */
                write_all(file, held, kept);
                (void)sys(__NR_exit, 0);
            }
        }
        if (kernel >= 0 && wait[1].revents) {
            /* One record a read: "level,sequence,microseconds,flags;text". */
            length = sys(__NR_read, kernel, text, sizeof(text) - 1);
            if (length > 0) {
                unsigned long micro = 0;
                const char *field = text, *message;
                unsigned int commas = 0, used;

                text[length] = 0;
                for (; *field && commas < 2; ++field)
                    commas += *field == ',';
                for (; *field >= '0' && *field <= '9'; ++field)
                    micro = micro * 10 + (unsigned long)(*field - '0');
                for (message = field; *message && *message != ';'; ++message) {}
                if (*message == ';') {
                    used = format(line, sizeof(line) - 1, "[%lu.%lu%lu%lu] ", micro / 1000000,
                                  micro / 100000 % 10, micro / 10000 % 10, micro / 1000 % 10);
                    for (++message; *message && *message != '\n' && used < sizeof(line) - 2; ++message)
                        line[used++] = *message;
                    line[used++] = '\n';
                    write_all(file, line, used);
                }
            } else if (length != -EAGAIN && length != -EINTR && length != -EPIPE) {
                wait[1].fd = -1;
            }
        }
    }
}

#define LOGS_KEPT 20

/* Moves the log of the start before, amithlon/log.txt, into amithlon/logs
 * as NNN-MACHINE.txt: the next number, and the machine as the kernel's DMI
 * line in that log names it ("Apple Inc. MacBookAir7,1/Mac-..." gives
 * 007-Apple-Inc.-MacBookAir7,1.txt). The LOGS_KEPT newest are kept, so
 * that a round of tests on several computers loses nothing.
 */
static void log_keep_old(void)
{
    struct directory_entry {
        unsigned long long inode;
        long long offset;
        unsigned short length;
        unsigned char type;
        char name[];
    };
    static char entries[8192], text[32768];
    unsigned long newest = 0;
    char machine[48] = "unknown", path[128];
    long directory, size, length;

    length = read_text("/medium/amithlon/log.txt", text, sizeof(text));
    if (length < 0)
        return;
    for (long at = 0; at < length; ++at) {
        const char *line = text + at, *name;
        unsigned int used = 0;

        if (at && text[at - 1] != '\n')
            continue;
        for (name = line; *name && *name != '\n' && !text_starts(name, "] DMI: "); ++name) {}
        if (!text_starts(name, "] DMI: "))
            continue;
        name += 7;
        if (text_starts(name, "SMBIOS") || text_starts(name, "Memory") || *name == '[')
            continue;
        for (; *name && *name != '\n' && *name != '/' && *name != ',' && used + 1 < sizeof(machine); ++name) {
            char c = *name;

            if (c == ' ')
                c = '-';
            if (((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                 c == '-' || c == '.' || c == '_') && !(c == '-' && used && machine[used - 1] == '-'))
                machine[used++] = c;
        }
        if (used) {
            machine[used] = 0;
            break;
        }
    }

    (void)sys(__NR_mkdir, "/medium/amithlon/logs", 0755);
    directory = sys(__NR_open, "/medium/amithlon/logs", O_RDONLY | O_DIRECTORY);
    if (directory >= 0) {
        while ((size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0) {
            for (long position = 0; position < size;) {
                const struct directory_entry *entry = (const void *)(entries + position);
                const char *digits = entry->name;
                unsigned long number;

                position += entry->length;
                if (*digits < '0' || *digits > '9')
                    continue;
                number = parse_number(&digits);
                if (*digits != '-')
                    continue;
                if (number > newest)
                    newest = number;
            }
        }
        (void)sys(__NR_close, directory);
    }
    /* format() has no field widths: three digits by hand, so that the
     * names sort in order. */
    (void)format(path, sizeof(path), "/medium/amithlon/logs/%lu%lu%lu-%s.txt", (newest + 1) / 100 % 10,
                 (newest + 1) / 10 % 10, (newest + 1) % 10, machine);
    if (sys(__NR_rename, "/medium/amithlon/log.txt", path) < 0)
        return;
    /* Those beyond the newest LOGS_KEPT. */
    directory = sys(__NR_open, "/medium/amithlon/logs", O_RDONLY | O_DIRECTORY);
    if (directory < 0)
        return;
    while ((size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0) {
        for (long position = 0; position < size;) {
            const struct directory_entry *entry = (const void *)(entries + position);
            const char *digits = entry->name;
            unsigned long number;

            position += entry->length;
            if (*digits < '0' || *digits > '9')
                continue;
            number = parse_number(&digits);
            if (*digits == '-' && number + LOGS_KEPT <= newest + 1) {
                (void)format(path, sizeof(path), "/medium/amithlon/logs/%s", entry->name);
                (void)sys(__NR_unlink, path);
            }
        }
    }
    (void)sys(__NR_close, directory);
}

/* Starts the log: amithlon/log.txt on the medium; the logs of the starts
 * before are in amithlon/logs (log_keep_old). From now on the standard output of
 * this program, and so of every later stage and of the emulator, is a
 * pseudo-terminal that the log writer reads. A terminal and not a pipe,
 * because the emulator's C library buffers what it prints into a pipe and
 * the last lines before a crash would be lost.
 *
 * On a medium that is only read there is no file, and the writer serves the
 * screen and the serial port alone.
 */
static void log_start(void)
{
    char slave_path[32];
    int number = 0, unlock = 0;
    long master, slave, file = -1, screen;

    if (!medium_read_only) {
        log_keep_old();
        file = sys(__NR_open, "/medium/amithlon/log.txt", O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0644);
        if (file < 0) {
            print("init: could not create amithlon/log.txt on the medium (error %ld)\n", -file);
            return;
        }
    }
    if (sys(__NR_mount, "devpts", "/dev/pts", "devpts", MS_NOSUID | MS_NOEXEC, "ptmxmode=0600") ||
        (master = sys(__NR_open, "/dev/pts/ptmx", O_RDWR | O_NOCTTY)) < 0 ||
        sys(__NR_ioctl, master, 0x40045431 /* TIOCSPTLCK */, &unlock) ||
        sys(__NR_ioctl, master, 0x80045430 /* TIOCGPTN */, &number)) {
        print("init: no pseudo-terminal for the log; there will be no log file\n");
        (void)sys(__NR_close, file);
        return;
    }
    (void)format(slave_path, sizeof(slave_path), "/dev/pts/%d", number);
    slave = sys(__NR_open, slave_path, O_RDWR | O_NOCTTY);
    screen = sys(__NR_dup, 1);
    if (slave < 0 || screen < 0) {
        print("init: no pseudo-terminal for the log; there will be no log file\n");
        return;
    }
    /* Lines pass through as they are printed. The screen and the serial
     * port, being terminals themselves, add the carriage return. */
    {
        struct { unsigned int input, output, control, local; unsigned char rest[20]; } settings;

        if (sys(__NR_ioctl, slave, 0x5401 /* TCGETS */, &settings) == 0) {
            settings.output &= ~1U /* OPOST */;
            (void)sys(__NR_ioctl, slave, 0x5402 /* TCSETS */, &settings);
        }
    }
    if (sys(__NR_fork) == 0) {
        (void)sys(__NR_prctl, 15 /* PR_SET_NAME */, "logwriter");
        (void)sys(__NR_close, slave);
        (void)sys(__NR_close, 1);
        (void)sys(__NR_close, 2);
        log_writer(master, screen, file);
    }
    (void)sys(__NR_dup2, slave, 1);
    (void)sys(__NR_dup2, slave, 2);
    (void)sys(__NR_close, slave);
    (void)sys(__NR_close, master);
    (void)sys(__NR_close, screen);
    (void)sys(__NR_close, file);
    print(medium_read_only ? "init: there is no log file, since the boot medium is only read\n" :
          "init: this log is amithlon/log.txt on the boot medium\n");
}

/* Runs /originals, if the medium is that of a prebuilt stick, and waits
 * for it. */
static void run_originals(void)
{
    char status[144];        /* struct stat */
    long child;
    int ended = 0;

    if (sys(__NR_stat, "/medium/amithlon/originals.list", status) != 0)
        return;
    child = sys(__NR_fork);
    if (child == 0) {
        (void)execute("/originals");
        print("init: could not start /originals\n");
        (void)sys(__NR_exit, 1);
    }
    if (child > 0)
        (void)sys(__NR_wait4, child, &ended, 0, 0);
}

int main(void)
{
    char medium[64];
    int kept = 0, sysfs, mounted = 0, given;

    /* The first program has no standard output yet. */
    (void)console_open();
    /* Ctrl-Alt-Del on a keyboard that Linux drives would restart the
     * machine on the spot, with nothing written out. Told this, the kernel
     * sends process 1 a signal instead, which nothing here acts on: the
     * keys are the Amiga's. */
    (void)sys(__NR_reboot, 0xfee1dead, 0x28121969, 0 /* LINUX_REBOOT_CMD_CAD_OFF */);
    /* /proc stays mounted: the later stages read the kernel command line. */
    (void)sys(__NR_mount, "proc", "/proc", "proc", 0, 0);
    sysfs = sys(__NR_mount, "sysfs", "/sys", "sysfs", 0, 0) == 0;
    if (sysfs) {
        kept = bind_virtio_disks();
        /* Intel's IDE controllers of BIOS PCs: the medium may be on one.
         * Not in the virtual machine without a medium, where /cdinit loads
         * it in its own time. */
        if (boot_option("amithlon.medium"))
            (void)load_module("/cd-ata_piix.ko", "");
        mounted = boot_option_value("amithlon.medium", medium, sizeof(medium)) && medium[0] &&
                  mount_medium(medium);
    }
    /* From here on the command line has what amithlon/options.txt adds. */
    if (mounted)
        options_file();
    /* Before anything is written to the medium: the times of its files
     * depend on it. (The FAT driver reads the offset each time it converts
     * one, fs/fat/misc.c, so mounting it first does no harm.) After the
     * options file, which may have amithlon.timezone= and amithlon.rtc=. */
    local_clock_start();
    if (mounted) {
        kept = !medium_read_only;
        if (!boot_option("amithlon.log=off"))
            log_start();
    }
    {
        /* Written by mkinitramfs.py: the commit the system was built from. */
        char version[160];

        if (read_text("/version", version, sizeof(version)) > 0)
            print("init: this system was %s\n", version);
    }
    /* A prebuilt stick has nothing of Amithlon on it until /originals has
     * made it from the user's CD (originals.c): the emulator's files, and
     * the boot disk that bind_images() wants. */
    if (mounted && !medium_read_only)
        run_originals();
    /* The kernel stops unpacking the initramfs at the first damaged byte
     * ("Initramfs unpacking failed: no cpio magic") and starts this program
     * all the same, without what came after it. The emulator, of the
     * original files, comes last. (An Atom D2550 with a firmware of 2013,
     * twice in a row with one stick that started three other machines,
     * 2026-10-29.) */
    {
        char status[144];        /* struct stat */

        if (sys(__NR_stat, "/linuxrc", status) != 0 && !boot_option("amithlon.install=update"))
            print("init: THE START IMAGE ARRIVED INCOMPLETE: the emulator, /linuxrc, is missing, and so is "
                  "everything after the place where the kernel stopped unpacking it (its line "
                  "\"Initramfs unpacking failed\" is above). The image on the stick is the same for "
                  "every machine: if it starts others, this machine's firmware read it wrongly, or "
                  "its memory changed it. Try another USB socket, or write the image to the stick "
                  "again\n");
    }
    if (mounted) {
        options_report();
        bind_images();
        firmware_links();
    }
    if (sysfs) {
        machine_report();
        /* The installer and the settings screen, instead of the Amiga. */
        if (boot_option("amithlon.install")) {
            (void)execute("/installer");
            print("init: could not start /installer\n");
        }
        given = give_disks(medium_number);
        if (given)
            kept = 1;
        choose_boot_disk(given);
        (void)sys(__NR_umount2, "/sys", 0);
    }
    local_clock_report();
    if (!kept) {
        print("init: no disks attached, boot disk is not persistent\n");
    } else if (sys(__NR_fork) == 0) {
        (void)sys(__NR_prctl, 15 /* PR_SET_NAME */, "disksync");
        for (;;) {
            sleep_ms(1000);
            (void)sys(__NR_sync);
        }
    }
    (void)execute("/pciinit");
    print("init: could not start /pciinit\n");
    return 2;
}
