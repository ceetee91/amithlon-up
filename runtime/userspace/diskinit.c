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
#include <linux/fcntl.h>
#include <linux/mount.h>
#include <linux/poll.h>

#define S_IFBLK 0060000
#define S_IFCHR 0020000

#define BOOT_DISK "/newdisk/uaefiles/diskfile_haage"
#define SECOND_DISK "/newdisk/uaefiles/testhard"
#define SHARED "/shared"

/* Reads a small file, without a trailing newline. Returns its length, or
 * -1 if it cannot be read.
 */
static long read_text(const char *path, char *text, unsigned long size)
{
    long fd = sys(__NR_open, path, O_RDONLY), length;

    if (fd < 0)
        return -1;
    length = sys(__NR_read, fd, text, size - 1);
    (void)sys(__NR_close, fd);
    if (length < 0)
        return -1;
    if (length && text[length - 1] == '\n')
        --length;
    text[length] = 0;
    return length;
}

/* The device number mknod expects. */
static unsigned long device_number(unsigned long major, unsigned long minor)
{
    return ((major & 0xfffUL) << 8) | (minor & 0xffUL) | ((minor & ~0xffUL) << 12);
}

static unsigned long parse_number(const char **text)
{
    unsigned long number = 0;

    for (; **text >= '0' && **text <= '9'; ++*text)
        number = number * 10 + (unsigned long)(**text - '0');
    return number;
}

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

/* Copies the value of KEY= from the text of a uevent file. Returns 1 if the
 * key is there.
 */
static int uevent_value(const char *text, const char *key, char *value, unsigned long size)
{
    for (const char *line = text; *line;) {
        unsigned long matched = 0, used = 0;

        while (key[matched] && line[matched] == key[matched]) ++matched;
        if (!key[matched] && line[matched] == '=') {
            for (line += matched + 1; *line && *line != '\n' && used + 1 < size; ++line)
                value[used++] = *line;
            value[used] = 0;
            return 1;
        }
        while (*line && *line != '\n') ++line;
        if (*line) ++line;
    }
    return 0;
}

static char medium_device[32];
static unsigned long medium_number;

/* Looks for a partition with this GPT name among the block devices the
 * kernel knows now. Returns its device number, or 0, and leaves the
 * kernel's name for it in medium_device.
 */
static unsigned long find_partition(const char *wanted)
{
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
                !uevent_value(text, "PARTNAME", name, sizeof(name)) || !text_equal(name, wanted) ||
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

/* Waits for the medium and mounts it. Returns 1 if it is mounted.
 */
static int mount_medium(const char *name)
{
    unsigned long device = 0, seconds = boot_option_number("amithlon.medium_wait", 30);
    long result;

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
    print("init: the boot medium is %s, mounted on /medium\n", medium_device);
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
#define PROBE_BYTES (68 * 1024) /* reaches the signatures looked for in filesystem() */
#define BLKROSET 0x125d
#define BLKSSZGET 0x1268

struct block {
    char name[32];
    char disk[32];              /* a partition: the disk it is on */
    unsigned long device;       /* as mknod wants it */
    unsigned long sectors;      /* of 512 bytes */
    unsigned int partition;     /* its number; 0: a whole disk */
    char label[40], uuid[40];   /* a partition: PARTNAME and PARTUUID */
};

struct wanted {
    char kind;                  /* 's'erial, 'w'wid, part'u'uid, part'l'abel */
    char value[72];
    int read_only, confirmed;
    int matches;
    struct block found;
};

static struct block blocks[96];
static unsigned int block_count;
static unsigned char probe[PROBE_BYTES];

static unsigned int text_length(const char *text)
{
    unsigned int length = 0;

    while (text[length]) ++length;
    return length;
}

static int text_starts(const char *text, const char *start)
{
    while (*start && *text == *start) {
        ++text;
        ++start;
    }
    return !*start;
}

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

/* Removes spaces at both ends and replaces what a log line cannot carry. */
static void tidy(char *text)
{
    unsigned int start = 0, length = text_length(text), i;

    while (length && (text[length - 1] == ' ' || text[length - 1] == '\n')) --length;
    while (start < length && text[start] == ' ') ++start;
    for (i = 0; start + i < length; ++i)
        text[i] = text[start + i] < ' ' || text[start + i] > '~' ? '?' : text[start + i];
    text[i] = 0;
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

/* Reads an attribute of a block device from /sys, tidied; empty if it is
 * not there.
 */
static void attribute(const char *name, const char *file, char *text, unsigned long size)
{
    char path[160];

    (void)format(path, sizeof(path), "/sys/class/block/%s/%s", name, file);
    if (read_text(path, text, size) < 0)
        text[0] = 0;
    tidy(text);
}

static unsigned long attribute_number(const char *name, const char *file)
{
    char text[32];
    const char *digits = text;

    attribute(name, file, text, sizeof(text));
    return parse_number(&digits);
}

/* The serial numbers a disk may be named by: up to three, as different
 * parts of the kernel report them. Returns how many.
 *
 *   - "serial" of the device itself (virtio) or of the device it sits on:
 *     an NVMe controller, or the USB device, which is what "lsblk -o
 *     SERIAL" shows for a disk on USB;
 *   - the SCSI "unit serial number" page, which for a disk on SATA is the
 *     drive's own serial number.
 */
static unsigned int serials(const char *name, char found[3][64])
{
    char path[400], link[320];
    unsigned char page[80];
    unsigned int count = 0;
    long length, fd;

    (void)format(path, sizeof(path), "/sys/class/block/%s", name);
    length = sys(__NR_readlink, path, link, sizeof(link) - 1);
    if (length > 0) {
        link[length] = 0;
        /* The link is relative to /sys/class/block; go up from the device
         * itself until something has a serial number, but not past a USB
         * device: above it are hubs, which have serial numbers too. */
        for (unsigned int level = 0; level < 8 && length > 0; ++level) {
            long file;

            (void)format(path, sizeof(path), "/sys/class/block/%s/serial", link);
            if (read_text(path, found[count], 64) > 0) {
                tidy(found[count]);
                if (found[count][0])
                    ++count;
                break;
            }
            (void)format(path, sizeof(path), "/sys/class/block/%s/idVendor", link);
            file = sys(__NR_open, path, O_RDONLY);
            if (file >= 0) {
                (void)sys(__NR_close, file);
                break;
            }
            while (length > 0 && link[length - 1] != '/') --length;
            if (length > 0) link[--length] = 0;
        }
    }
    (void)format(path, sizeof(path), "/sys/class/block/%s/device/vpd_pg80", name);
    fd = sys(__NR_open, path, O_RDONLY);
    if (fd >= 0) {
        length = sys(__NR_read, fd, page, sizeof(page));
        (void)sys(__NR_close, fd);
        if (length > 4 && page[1] == 0x80 && page[3] && 4 + (long)page[3] <= length && page[3] < 64) {
            memcpy(found[count], page + 4, page[3]);
            found[count][page[3]] = 0;
            tidy(found[count]);
            if (found[count][0] && !(count && text_equal(found[count], found[0])))
                ++count;
        }
    }
    return count;
}

/* The world-wide identifier of a disk, if the kernel has one. */
static void wwid(const char *name, char *text, unsigned long size)
{
    attribute(name, "wwid", text, size);
    if (!text[0])
        attribute(name, "device/wwid", text, size);
}

/* "ATA Samsung SSD 860", from what the kernel was told. */
static void model(const char *name, char *text, unsigned int size)
{
    char vendor[32], product[64];

    attribute(name, "device/vendor", vendor, sizeof(vendor));
    attribute(name, "device/model", product, sizeof(product));
    /* A PCI device has a "vendor" too: a number. */
    if (text_starts(vendor, "0x"))
        vendor[0] = 0;
    (void)format(text, size, "%s%s%s", vendor, vendor[0] && product[0] ? " " : "",
                 product[0] ? product : vendor[0] ? "" : "no model name");
}

static void size_text(unsigned long sectors, char *text, unsigned int size)
{
    if (sectors >= 20480UL * 2048)
        (void)format(text, size, "%lu GiB", sectors / 2048 / 1024);
    else
        (void)format(text, size, "%lu MiB", sectors / 2048);
}

/* Fills "blocks" with the disks and partitions the kernel knows now. */
static void scan_blocks(void)
{
    struct directory_entry {
        unsigned long inode;
        long offset;
        unsigned short length;
        unsigned char type;
        char name[];
    };
    static char entries[8192];
    long directory = sys(__NR_open, "/sys/class/block", O_RDONLY | O_DIRECTORY), size;

    block_count = 0;
    if (directory < 0)
        return;
    while ((size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0) {
        for (long position = 0; position < size;) {
            const struct directory_entry *entry = (const void *)(entries + position);
            struct block *block = &blocks[block_count];
            char path[96], text[512], value[40];
            const char *digits;
            unsigned long major;

            position += entry->length;
            if (entry->name[0] == '.' || text_length(entry->name) >= sizeof(block->name) ||
                block_count == sizeof(blocks) / sizeof(blocks[0]))
                continue;
            memset(block, 0, sizeof(*block));
            (void)format(block->name, sizeof(block->name), "%s", entry->name);
            (void)format(path, sizeof(path), "/sys/class/block/%s/uevent", entry->name);
            if (read_text(path, text, sizeof(text)) <= 0 ||
                !uevent_value(text, "MAJOR", value, sizeof(value)))
                continue;
            digits = value;
            major = parse_number(&digits);
            if (!uevent_value(text, "MINOR", value, sizeof(value)))
                continue;
            digits = value;
            block->device = device_number(major, parse_number(&digits));
            if (uevent_value(text, "PARTN", value, sizeof(value))) {
                char link[320];
                long length, end;

                digits = value;
                block->partition = (unsigned int)parse_number(&digits);
                (void)uevent_value(text, "PARTNAME", block->label, sizeof(block->label));
                (void)uevent_value(text, "PARTUUID", block->uuid, sizeof(block->uuid));
                /* ".../block/sda/sda1": the disk is the directory above. */
                (void)format(path, sizeof(path), "/sys/class/block/%s", entry->name);
                length = sys(__NR_readlink, path, link, sizeof(link) - 1);
                while (length > 0 && link[length - 1] != '/') --length;
                end = --length;
                while (length > 0 && link[length - 1] != '/') --length;
                if (!block->partition || end <= length || end - length >= (long)sizeof(block->disk))
                    continue;
                memcpy(block->disk, link + length, (unsigned long)(end - length));
            } else {
                /* A whole device: only disks. A CD-ROM drive is SCSI type 5. */
                attribute(entry->name, "device/type", value, sizeof(value));
                if ((value[0] && !text_equal(value, "0")) || text_starts(entry->name, "sr") ||
                    text_starts(entry->name, "loop") || text_starts(entry->name, "ram"))
                    continue;
            }
            block->sectors = attribute_number(entry->name, "size");
            ++block_count;
        }
    }
    (void)sys(__NR_close, directory);
    /* In the order of their names, for the list in the log. */
    for (unsigned int i = 1; i < block_count; ++i) {
        struct block moved = blocks[i];
        unsigned int at = i;

        for (; at; --at) {
            const char *a = blocks[at - 1].name, *b = moved.name;

            while (*a && *a == *b) {
                ++a;
                ++b;
            }
            if ((unsigned char)*a <= (unsigned char)*b)
                break;
            blocks[at] = blocks[at - 1];
        }
        blocks[at] = moved;
    }
}

/* Is this device mounted? Each line of mountinfo has "major:minor" as its
 * third word, the numbers as the kernel prints them.
 */
static int mounted(const struct block *block)
{
    static char text[4096];
    char number[32];
    long fd = sys(__NR_open, "/proc/self/mountinfo", O_RDONLY), length;
    unsigned int wanted;

    attribute(block->name, "dev", number, sizeof(number));
    wanted = text_length(number);
    if (fd < 0 || !wanted)
        return fd < 0;          /* cannot tell: treat it as mounted */
    length = sys(__NR_read, fd, text, sizeof(text) - 1);
    (void)sys(__NR_close, fd);
    if (length < 0)
        return 1;
    text[length] = 0;
    for (const char *line = text; *line;) {
        unsigned int spaces = 0;

        for (; *line && *line != '\n' && spaces < 2; ++line)
            spaces += *line == ' ';
        if (text_starts(line, number) && line[wanted] == ' ')
            return 1;
        while (*line && *line != '\n') ++line;
        if (*line) ++line;
    }
    return 0;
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

/* Reads the start of a device into "probe", through a node that exists only
 * for that long. Returns the number of bytes, or a negative error.
 */
static long probe_read(unsigned long device, unsigned int *block_size, int make_read_only)
{
    long fd, length = 0;
    int one = 1, size = 512;

    (void)sys(__NR_unlink, "/disk-probe");
    if (sys(__NR_mknod, "/disk-probe", S_IFBLK | 0600, device))
        return -EIO;
    fd = sys(__NR_open, "/disk-probe", O_RDONLY);
    (void)sys(__NR_unlink, "/disk-probe");
    if (fd < 0)
        return fd;
    if (make_read_only && sys(__NR_ioctl, fd, BLKROSET, &one))
        length = -EROFS;
    (void)sys(__NR_ioctl, fd, BLKSSZGET, &size);
    if (block_size)
        *block_size = (unsigned int)size;
    while (length >= 0 && length < PROBE_BYTES) {
        long got = sys(__NR_pread64, fd, probe + length, PROBE_BYTES - length, length);

        if (got == -EINTR)
            continue;
        if (got < 0)
            length = got;
        if (got <= 0)
            break;
        length += got;
    }
    (void)sys(__NR_close, fd);
    if (length >= 0 && length < PROBE_BYTES)
        memset(probe + length, 0, (unsigned long)(PROBE_BYTES - length));
    return length;
}

static int same_bytes(const void *a, const void *b, unsigned long bytes)
{
    const unsigned char *x = a, *y = b;

    while (bytes && *x == *y) {
        ++x;
        ++y;
        --bytes;
    }
    return !bytes;
}

static int probe_has(unsigned long offset, const char *text)
{
    for (; *text; ++text, ++offset)
        if (probe[offset] != (unsigned char)*text)
            return 0;
    return 1;
}

/* The file system whose signature is in "probe", or null. The list is of
 * what is found on PCs' disks; anything not on it counts as unknown data,
 * which is refused all the same.
 */
static const char *filesystem(void)
{
    static const struct { unsigned long offset; const char *signature, *name; } known[] = {
        {3, "NTFS    ", "an NTFS file system (Windows)"},
        {3, "EXFAT   ", "an exFAT file system"},
        {3, "-FVE-FS-", "a BitLocker volume (Windows)"},
        {0, "LUKS\xba\xbe", "an encrypted volume (LUKS)"},
        {0, "XFSB", "an XFS file system (Linux)"},
        {1080, "\x53\xef", "an ext2, ext3 or ext4 file system (Linux)"},
        {0x10040, "_BHRfS_M", "a btrfs file system (Linux)"},
        {1024, "\x10\x20\xf5\xf2", "an F2FS file system (Linux)"},
        {4086, "SWAPSPACE2", "Linux swap space"},
        {4086, "SWAP-SPACE", "Linux swap space"},
        {536, "LVM2 001", "an LVM physical volume (Linux)"},
        {32, "NXSB", "an APFS container (macOS)"},
        {1024, "H+", "an HFS+ file system (macOS)"},
        {1024, "HX", "an HFS+ file system (macOS)"},
        {32769, "CD001", "an ISO 9660 file system"},
    };

    for (unsigned int i = 0; i < sizeof(known) / sizeof(known[0]); ++i)
        if (probe_has(known[i].offset, known[i].signature))
            return known[i].name;
    return 0;
}

/* A FAT file system's first block: the jump, 512 to 4096 bytes a sector, a
 * power of two of sectors a cluster, one or two tables, and the mark at
 * the end.
 */
static int fat(void)
{
    unsigned int sector = probe[11] | (unsigned int)probe[12] << 8;

    return probe[510] == 0x55 && probe[511] == 0xaa && (probe[0] == 0xeb || probe[0] == 0xe9) &&
           (sector == 512 || sector == 1024 || sector == 2048 || sector == 4096) &&
           probe[13] && !(probe[13] & (probe[13] - 1)) && (probe[16] == 1 || probe[16] == 2) &&
           (probe_has(54, "FAT") || probe_has(82, "FAT32"));
}

/* What "probe" says is on the device, as a sentence part. Returns
 * 'a' Amiga (RDB), 'z' nothing (zeros), 'f' FAT, or 'o' other.
 */
static char contents(char *text, unsigned int size)
{
    const char *name = filesystem();
    unsigned int used, entries = 0;

    for (unsigned int block = 0; block < 16; ++block) {
        if (probe_has(block * 512UL, "RDSK")) {
            (void)format(text, size, "an Amiga partition table (RDB) in block %u", block);
            return 'a';
        }
    }
    if (probe_has(512, "EFI PART")) {
        (void)format(text, size, "a GPT partition table");
        return 'o';
    }
    if (fat()) {
        (void)format(text, size, "a FAT file system");
        return 'f';
    }
    if (name) {
        (void)format(text, size, "%s", name);
        return 'o';
    }
    used = format(text, size, "a PC partition table (MBR) with partitions of type");
    for (unsigned int entry = 0; entry < 4 && probe[510] == 0x55 && probe[511] == 0xaa; ++entry) {
        unsigned int kind = probe[446 + 16 * entry + 4];

        if (kind) {
            used += format(text + used, size - used, "%s %x", entries ? "," : "", kind);
            ++entries;
        }
    }
    if (entries)
        return 'o';
    for (unsigned int i = 0; i < PROBE_BYTES; ++i) {
        if (probe[i]) {
            (void)format(text, size, "data that is not recognised");
            return 'o';
        }
    }
    (void)format(text, size, "nothing (its first %u kB are zeros)", PROBE_BYTES / 1024);
    return 'z';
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
 */
static void log_start(void)
{
    char slave_path[32];
    int number = 0, unlock = 0;
    long master, slave, file, screen;

    log_keep_old();
    file = sys(__NR_open, "/medium/amithlon/log.txt", O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0644);
    if (file < 0) {
        print("init: could not create amithlon/log.txt on the medium (error %ld)\n", -file);
        return;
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
    print("init: this log is amithlon/log.txt on the boot medium\n");
}

int main(void)
{
    char medium[64];
    int kept = 0, sysfs, mounted = 0;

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
        kept = 1;
        if (!boot_option("amithlon.log=off"))
            log_start();
    }
    {
        /* Written by mkinitramfs.py: the commit the system was built from. */
        char version[160];

        if (read_text("/version", version, sizeof(version)) > 0)
            print("init: this system was %s\n", version);
    }
    /* The kernel stops unpacking the initramfs at the first damaged byte
     * ("Initramfs unpacking failed: no cpio magic") and starts this program
     * all the same, without what came after it. The emulator, of the
     * original files, comes last. (An Atom D2550 with a firmware of 2013,
     * twice in a row with one stick that started three other machines,
     * 2026-10-29.) */
    {
        char status[144];        /* struct stat */

        if (sys(__NR_stat, "/linuxrc", status) != 0)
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
        if (give_disks(medium_number))
            kept = 1;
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
