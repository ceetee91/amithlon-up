// SPDX-License-Identifier: GPL-2.0-only
/* Init stage /cdinit: the CD-ROM drives, where the emulator looks for them.
 *
 * The emulator finds SCSI devices the way a program did under Linux 2.4:
 * when the Amiga starts, and again at every reset, it opens the generic
 * SCSI devices under their old names, /dev/sga to /dev/sgp in that order,
 * asks each for its SCSI address and type, and its cdrom.device numbers
 * the ones of type 5 (CD-ROM) from 0 in the order it found them: /dev/sga
 * is unit 0, which AmigaOS mounts as CD0:, /dev/sgb unit 1, and so on. Of
 * /proc/scsi/sg it reads host_strs. A device it opens later than that it
 * does not see until the next reset. It then sends SCSI commands to each
 * drive itself, through the "sg" interface, with the 32-bit layout of the
 * request. Three things are set up for that:
 *
 *   - The kernel's own drivers for the drives (cdrom, sr_mod, sg, and
 *     ata_piix for the IDE drive of QEMU's "pc" machine; AHCI and USB
 *     storage are built into the kernel) are loaded, and each drive's
 *     device node is copied into /dev as /dev/cdunitN, N its unit: the
 *     initramfs has a static /dev, so nothing appears there by itself.
 *   - amithlon_sg_front is loaded with one front device per unit. Those
 *     are the devices the emulator really talks to, and /dev/sga, /dev/sgb
 *     ... are made links to them. The module hands each command to the
 *     helper process /cdbridge (cd_bridge.c), which owns the real drives.
 *   - /proc/scsi/sg is replaced by a directory that holds what the
 *     emulator should see: the file host_strs, which Linux 2.4 had, and the
 *     kernel's own files, with the lists of devices cut down to the drives
 *     given to the Amiga, in the order of their units.
 *
 * Units: every drive found here gets one, in order: the drive made of the
 * image file first, then the others by their number sgN, which is the
 * order in which the kernel found them (on a laptop the built-in drive
 * before a USB one). Beyond those there is one unit more, and at least two
 * in all, that waits for a drive plugged in later: the emulator would not
 * see a new device before the next reset, so the unit has to be there from
 * the start; until a drive comes it is an empty drive. amithlon.cd_units=N
 * sets the number of units (1 to 8, ASG_UNITS); with fewer units than
 * drives the drives beyond the last unit are left alone.
 *
 * Which drives: to the kernel every SATA disk and every USB stick is a SCSI
 * device with a generic node too, so "the first one" will not do on a real
 * machine. Only a device of SCSI type 5, a CD-ROM, is ever chosen; the
 * emulator is never shown a disk here. Everything else rests on that: the
 * emulator may send the drives nearly any command (below), and the nodes
 * made here, /dev/cdunitN, are the only SCSI devices those commands can
 * reach (and the ones /cdbridge takes later, which it checks the same
 * way). find_drives() is where the type is read; /cdbridge and the module
 * both ask the opened device for its type again and stop if it is not 5.
 *
 * Which commands: all that the software on the Amiga sends, except a
 * short list that could harm a drive, as the original Amithlon passed all;
 * the list and the reasons are in the module (denied()). The kernel option
 * amithlon.cd_commands=strict goes back to passing only the few commands
 * that mounting and reading a data CD takes. Every command that is not
 * passed on is in the kernel's log, and so in amithlon/log.txt.
 *
 * A machine without a drive can be given one made of an image file: with
 * amithlon/cd.iso on the boot medium, the kernel's USB mass-storage gadget
 * presents that file as a USB CD-ROM drive on a USB controller that exists
 * only in software (dummy_hcd), and the kernel's USB storage driver finds
 * it like any other. The kernel option amithlon.cd= chooses: "drive" (real
 * drives only), "image" (the file only), "none" (no unit at all, and
 * AmigaOS has no CD0:), or by default the file if it is there, as unit 0,
 * and the real drives after it.
 *
 * Without any drive at the start the units wait for one: the first drive
 * plugged in becomes CD0:. /sys stays mounted. Failures of what the
 * emulator cannot do without power the machine off. Otherwise /coreinit is
 * started.
 */
#include "sys.h"
#include <sys/stat.h>
#include <linux/fcntl.h>
#include <linux/mount.h>
#include "amithlon_sg_bridge.h"

#define DEVTMPFS "/compat/devtmpfs"
#define SG_VIEW "/compat/proc-scsi-sg"
#define CD_IMAGE "/medium/amithlon/cd.iso"
/* The stick this system was started from, if it holds the image of the
 * install CD (mkiso.py): /init makes the node, and it is the CD. */
#define CD_STICK "/medium-disc"
#define MAX_GENERIC 32
#define DEFAULT_UNITS 2     /* at least, when amithlon.cd_units= does not say */

__attribute__((noreturn))
static void fail(const char *what)
{
    print("cdinit: %s; powering off\n", what);
    power_off();
    (void)sys(__NR_exit, 1);
    __builtin_unreachable();
}

static void load(const char *path, const char *parameters)
{
    long result = load_module(path, parameters);

    if (result && result != -EEXIST) {      /* /init has loaded some already */
        print("cdinit: could not load %s (error %ld)\n", path, -result);
        fail("a CD-ROM driver is missing");
    }
}

static long read_text(const char *path, char *text, unsigned long size)
{
    long fd = sys(__NR_open, path, O_RDONLY), length;

    if (fd < 0)
        return -1;
    length = sys(__NR_read, fd, text, size - 1);
    (void)sys(__NR_close, fd);
    if (length < 0)
        return -1;
    text[length] = 0;
    return length;
}

static void create_file(const char *path, const char *content, unsigned long length)
{
    long fd = sys(__NR_open, path, O_WRONLY | O_CREAT | O_EXCL, 0444);

    if (fd < 0 || sys(__NR_write, fd, content, length) != (long)length || sys(__NR_close, fd))
        fail("could not prepare /proc/scsi/sg");
}

/* Is sgN on USB? Its place in /sys says: the path goes through a USB
 * device ("../../devices/pci0000:00/0000:00:14.0/usb1/1-2/...").
 */
static int on_usb(int number)
{
    char path[64], link[256];
    long length;

    (void)format(path, sizeof(path), "/sys/class/scsi_generic/sg%d", number);
    length = sys(__NR_readlink, path, link, sizeof(link) - 1);
    for (long i = 0; i + 4 <= length; ++i)
        if (link[i] == '/' && link[i + 1] == 'u' && link[i + 2] == 's' && link[i + 3] == 'b')
            return 1;
    return 0;
}

/* The numbers N of the generic SCSI devices sgN that are CD-ROM drives, at
 * most "room" of them; returns how many. With "gadget" only the drive made
 * of the image file counts, and otherwise only those that are not, the
 * drives of the machine (SATA, IDE) before those on USB and each by its
 * number: the order of the units, which does not then depend on whether
 * the kernel found a USB drive or the built-in one first.
 */
static unsigned int find_drives(int gadget, int numbers[], unsigned int room)
{
    unsigned int count = 0;

    for (int usb = 0; usb < 2; ++usb) {
        for (int number = 0; number < MAX_GENERIC && count < room; ++number) {
            char path[80], text[64];
            int is_gadget;

            (void)format(path, sizeof(path), "/sys/class/scsi_generic/sg%d/device/type", number);
            if (read_text(path, text, sizeof(text)) <= 0 || text[0] != '5' || text[1] != '\n')
                continue;
            (void)format(path, sizeof(path), "/sys/class/scsi_generic/sg%d/device/model", number);
            is_gadget = read_text(path, text, sizeof(text)) > 0 &&
                        text[0] == 'F' && text[1] == 'i' && text[2] == 'l' && text[3] == 'e' &&
                        text[4] == '-' && text[5] == 'C' && text[6] == 'D';
            if (is_gadget == gadget && (gadget || on_usb(number) == usb))
                numbers[count++] = number;
        }
        if (gadget)
            break;
    }
    return count;
}

/* Reads one of the drive's files in /sys into "text", without the spaces
 * and the newline at its end; empty if it cannot be read.
 */
static const char *drive_text(int drive, const char *file, char *text, unsigned long size)
{
    char path[160];
    long length;

    (void)format(path, sizeof(path), "/sys/class/scsi_generic/sg%d/device/%s", drive, file);
    length = read_text(path, text, size);
    if (length < 0)
        length = 0;
    while (length > 0 && (text[length - 1] == ' ' || text[length - 1] == '\n'))
        --length;
    text[length] = 0;
    return text;
}

/* Says what the drive is and how much data the kernel's driver for it
 * carries in one command, which software that reads audio or writes discs
 * can run into: the kernel refuses a larger command, and /cdbridge prints
 * that. The figure is in the "queue" directory of the drive's block device
 * (sr0, as a rule), whose name has to be looked up.
 */
static void describe_drive(int drive, int image, unsigned int unit)
{
    struct directory_entry {
        unsigned long inode;
        long offset;
        unsigned short length;
        unsigned char type;
        char name[];
    };
    char vendor[32], model[48], limit[32] = "", path[160], entries[1024];
    long directory, size;

    (void)format(path, sizeof(path), "/sys/class/scsi_generic/sg%d/device/block", drive);
    directory = sys(__NR_open, path, O_RDONLY | O_DIRECTORY);
    size = directory < 0 ? 0 : sys(__NR_getdents64, directory, entries, sizeof(entries));
    if (directory >= 0)
        (void)sys(__NR_close, directory);
    for (long position = 0; position < size;) {
        const struct directory_entry *entry = (const void *)(entries + position);

        position += entry->length;
        if (entry->name[0] != '.') {
            (void)format(path, sizeof(path), "block/%s/queue/max_hw_sectors_kb", entry->name);
            (void)drive_text(drive, path, limit, sizeof(limit));
            break;
        }
    }
    char letter[2] = {(char)('a' + unit), 0};

    print("cdinit: CD-ROM drive ready as /dev/sg%s: %s %s, sg%d%s; one command carries up to %s kB\n", letter,
          drive_text(drive, "vendor", vendor, sizeof(vendor)),
          drive_text(drive, "model", model, sizeof(model)), drive,
          image ? ", which is the image file amithlon/cd.iso on the medium" : "",
          limit[0] ? limit : "an unknown number of");
}

/* Is the USB storage driver still looking at a device it has taken? It
 * makes the SCSI host at once, and waits a second (its delay_use) before it
 * looks for what is behind it; until then the host has no device 0:0:0.
 */
static int usb_storage_scanning(void)
{
    for (unsigned int host = 0; host < 32; ++host) {
        char path[64], text[32];
        long length;

        (void)format(path, sizeof(path), "/sys/class/scsi_host/host%u/proc_name", host);
        length = read_text(path, text, sizeof(text));
        if (length > 0 && text[length - 1] == '\n')
            text[length - 1] = 0;
        if (length <= 0 || !text_equal(text, "usb-storage"))
            continue;
        (void)format(path, sizeof(path), "/sys/bus/scsi/devices/%u:0:0:0", host);
        if (sys(__NR_access, path, 0 /* F_OK */) != 0)
            return 1;
    }
    return 0;
}

/* Waits for drives to appear: a moment after their driver was loaded, or
 * for a USB drive a few seconds after the machine was switched on. Returns
 * when there is one and the USB storage driver is not still looking at a
 * device (for at most 3 s more), with all there are then. Without that
 * second condition a USB drive whose host was made just before could come
 * a millisecond after the first drive was found, and be taken as one
 * plugged in later (it was, in the test cdmulti on the hw machine).
 */
static unsigned int wait_for_drives(int gadget, unsigned int tenths, int numbers[], unsigned int room)
{
    unsigned int count = 0;

    for (unsigned int i = 0; i < tenths && !count; ++i) {
        count = find_drives(gadget, numbers, room);
        if (!count)
            sleep_ms(100);
    }
    for (unsigned int i = 0; count && !gadget && i < 30 && usb_storage_scanning(); ++i) {
        sleep_ms(100);
        count = find_drives(gadget, numbers, room);
    }
    return count;
}

/* Presents the image file as a USB CD-ROM drive. Returns 1 if the modules
 * for it could be loaded.
 */
static int image_drive_start(const char *image)
{
    char parameters[96];
    static const char *const modules[] = {
        "/gadget-configfs.ko", "/gadget-libcomposite.ko", "/gadget-usb_f_mass_storage.ko",
        "/gadget-dummy_hcd.ko",
    };

    for (unsigned int i = 0; i < sizeof(modules) / sizeof(modules[0]); ++i) {
        if (load_module(modules[i], "")) {
            print("cdinit: could not load %s; no CD-ROM drive from the image file\n", modules[i]);
            return 0;
        }
    }
    (void)format(parameters, sizeof(parameters), "file=%s cdrom=1 ro=1 removable=1", image);
    if (load_module("/gadget-g_mass_storage.ko", parameters)) {
        print("cdinit: the image file was not accepted as a CD\n");
        return 0;
    }
    return 1;
}

/* Copies a device node that the kernel created in devtmpfs into /dev. */
static void copy_node(const char *from_name, const char *to_name)
{
    char from[64], to[64];
    struct stat node;

    (void)format(from, sizeof(from), DEVTMPFS "/%s", from_name);
    (void)format(to, sizeof(to), "/dev/%s", to_name);
    if (sys(__NR_stat, from, &node) || sys(__NR_mknod, to, node.st_mode, node.st_rdev)) {
        print("cdinit: could not create %s\n", to);
        fail("a device node is missing");
    }
}

/* host_strs has one line per SCSI host: the name of its driver. */
static void create_host_strs(void)
{
    char text[1024];
    unsigned int used = 0;

    for (unsigned int host = 0; host < 32; ++host) {
        char path[64];
        long fd, size;

        (void)format(path, sizeof(path), "/sys/class/scsi_host/host%u/proc_name", host);
        fd = sys(__NR_open, path, O_RDONLY);
        if (fd < 0)
            break;
        size = sys(__NR_read, fd, text + used, sizeof(text) - 1 - used);
        (void)sys(__NR_close, fd);
        if (size > 0)
            used += (unsigned int)size;
    }
    create_file(SG_VIEW "/host_strs", text, used);
}

/* Creates one of the two files that have a line for each generic SCSI
 * device, with the lines of the drives given to the Amiga only, in the
 * order of their units, or empty.
 */
static void create_device_list(const char *name, const int drives[], unsigned int count)
{
    char from[96], to[96], text[4096], list[4096];
    unsigned long used = 0;
    long length;

    (void)format(from, sizeof(from), "/proc/scsi/sg/%s", name);
    (void)format(to, sizeof(to), SG_VIEW "/%s", name);
    length = read_text(from, text, sizeof(text));
    if (length < 0)
        fail("could not read /proc/scsi/sg");
    for (unsigned int i = 0; i < count; ++i) {
        const char *line = text, *end;

        for (int number = 0; number < drives[i] && *line; ++number) {
            while (*line && *line != '\n') ++line;
            if (*line) ++line;
        }
        for (end = line; *end && *end != '\n';) ++end;
        if (*end) ++end;
        for (; line < end && used < sizeof(list); ++line)
            list[used++] = *line;
    }
    create_file(to, list, used);
}

/* Makes the kernel's other files in /proc/scsi/sg appear in the view,
 * read-only, by mounting each over an empty file of the same name.
 */
static void bind_kernel_files(void)
{
    struct directory_entry {
        unsigned long inode;
        long offset;
        unsigned short length;
        unsigned char type;
        char name[];
    };
    char entries[2048];
    long directory = sys(__NR_open, "/proc/scsi/sg", O_RDONLY | O_DIRECTORY);
    long size;

    if (directory < 0)
        fail("there is no /proc/scsi/sg");
    while ((size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0) {
        for (long position = 0; position < size;) {
            const struct directory_entry *entry = (const void *)(entries + position);
            char from[96], to[96];

            position += entry->length;
            if (entry->name[0] == '.')
                continue;
            if (text_equal(entry->name, "devices") || text_equal(entry->name, "device_strs"))
                continue;
            (void)format(from, sizeof(from), "/proc/scsi/sg/%s", entry->name);
            (void)format(to, sizeof(to), SG_VIEW "/%s", entry->name);
            create_file(to, "", 0);
            if (sys(__NR_mount, from, to, 0, MS_BIND, 0) ||
                sys(__NR_mount, 0, to, 0,
                    MS_BIND | MS_REMOUNT | MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, 0))
                fail("could not prepare /proc/scsi/sg");
        }
    }
    (void)sys(__NR_close, directory);
}

int main(void)
{
    static const char *const drivers[] = {
        "/cd-cdrom.ko", "/cd-sr_mod.ko", "/cd-sg.ko", "/cd-ata_piix.ko",
    };
    char choice[16] = "", commands[16] = "", name[32], from[32], parameters[32];
    const char *file = CD_IMAGE;
    struct stat node;
    int drives[ASG_UNITS];
    unsigned int found = 0, image = 0, units = 0, wanted;
    int strict;

    if (sys(__NR_mount, "sysfs", "/sys", "sysfs", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, 0))
        fail("could not mount /sys");
    (void)boot_option_value("amithlon.cd", choice, sizeof(choice));
    if (choice[0] && !text_equal(choice, "none") && !text_equal(choice, "drive") && !text_equal(choice, "image"))
        print("cdinit: amithlon.cd=%s is not understood (drive, image, none); the image file if there is one "
              "and the drives are taken\n", choice);
    for (unsigned int i = 0; i < sizeof(drivers) / sizeof(drivers[0]); ++i)
        load(drivers[i], "");

    if (!text_equal(choice, "none") && !text_equal(choice, "drive") &&
        (sys(__NR_stat, file, &node) == 0 || sys(__NR_stat, file = CD_STICK, &node) == 0) && image_drive_start(file)) {
        found = image = wait_for_drives(1, 100, drives, 1);
        if (!image)
            print("cdinit: the CD-ROM drive made of %s did not appear\n", file);
    }
    if (!text_equal(choice, "none") && !text_equal(choice, "image"))
        /* The drives are found a moment after their driver is loaded. A
         * real machine has had the seconds /init waited for the medium.
         * Behind the image file, they are not waited for. */
        found += wait_for_drives(0, image ? 1 : boot_option("amithlon.medium") ? 30 : 50, drives + found,
                                 ASG_UNITS - found);

    /* One unit for each drive, one more for a drive plugged in later, and
     * at least DEFAULT_UNITS, unless amithlon.cd_units= says otherwise. */
    if (!text_equal(choice, "none")) {
        units = found + 1 > DEFAULT_UNITS ? found + 1 : DEFAULT_UNITS;
        if (units > ASG_UNITS)
            units = ASG_UNITS;
        wanted = (unsigned int)boot_option_number("amithlon.cd_units", units);
        if (wanted >= 1 && wanted <= ASG_UNITS)
            units = wanted;
        else
            print("cdinit: amithlon.cd_units=%u: there can be 1 to %d; %u are made\n", wanted, ASG_UNITS, units);
        if (found > units) {
            print("cdinit: %u CD-ROM drives and %u units (amithlon.cd_units=): the last %u drive%s left alone\n",
                  found, units, found - units, found - units == 1 ? " is" : "s are");
            found = units;
        }
    }

    (void)boot_option_value("amithlon.cd_commands", commands, sizeof(commands));
    strict = text_equal(commands, "strict");
    if (commands[0] && !strict && !text_equal(commands, "all"))
        print("cdinit: amithlon.cd_commands=%s is not understood (all, strict); taken as all\n", commands);

    if (units) {
        (void)format(parameters, sizeof(parameters), "units=%u%s", units, strict ? " strict=1" : "");
        load("/amithlon_sg_front.ko", parameters);
        if (sys(__NR_mount, "devtmpfs", DEVTMPFS, "devtmpfs", MS_NOSUID | MS_NOEXEC, 0))
            fail("could not mount devtmpfs");
        copy_node("amithlon_sg_backend", "amithlon_sg_backend");
        for (unsigned int unit = 0; unit < units; ++unit) {
            /* /cdbridge opens each drive as /dev/cdunitN, whatever its
             * number is. A drive that goes away and comes back, or one
             * that is plugged in later, it finds in /sys itself. */
            if (unit < found) {
                (void)format(from, sizeof(from), "sg%d", drives[unit]);
                (void)format(name, sizeof(name), "cdunit%u", unit);
                copy_node(from, name);
            }
            (void)format(name, sizeof(name), "amithlon_sg_front%u", unit);
            copy_node(name, name);
            (void)format(from, sizeof(from), "/dev/sga");
            from[7] = (char)('a' + unit);
            if (sys(__NR_symlink, name, from)) {
                print("cdinit: could not create %s\n", from);
                fail("a device node is missing");
            }
        }
        (void)sys(__NR_umount2, DEVTMPFS, 0);
    }

    if (sys(__NR_mount, "tmpfs", SG_VIEW, "tmpfs", MS_NOSUID | MS_NOEXEC, 0))
        fail("could not prepare /proc/scsi/sg");
    create_host_strs();
    /* Copies, never the kernel's own lists, even when the drive is the
     * only device. The emulator has not been seen to read them (of
     * /proc/scsi/sg its program names only host_strs); they are what a
     * program of 2001 would have found, the drives in the order of their
     * units, as they were at the start. */
    create_device_list("devices", drives, found);
    create_device_list("device_strs", drives, found);
    bind_kernel_files();
    if (sys(__NR_mount, SG_VIEW, "/proc/scsi/sg", 0, MS_BIND | MS_REC, 0) ||
        sys(__NR_mount, 0, "/proc/scsi/sg", 0,
            MS_BIND | MS_REMOUNT | MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, 0))
        fail("could not replace /proc/scsi/sg");

    if (!units) {
        print("cdinit: no CD-ROM drive (amithlon.cd=none); AmigaOS will have no CD0:\n");
    } else {
        for (unsigned int unit = 0; unit < found; ++unit)
            describe_drive(drives[unit], unit < image, unit);
        char last[2] = {(char)('a' + units - 1), 0};

        print("cdinit: %u CD-ROM unit%s for AmigaOS, cdrom.device units 0 to %u (/dev/sga to /dev/sg%s): %u with "
              "a drive, %u waiting for one plugged in later\n", units, units == 1 ? "" : "s", units - 1, last,
              found, units - found);
        if (strict)
            print("cdinit: amithlon.cd_commands=strict: only the commands that mounting a data CD takes "
                  "reach the drive; the others are refused, and listed in the kernel's log\n");
        else
            print("cdinit: every command of the Amiga's software reaches the drive, except the few "
                  "that could harm it (listed in the kernel's log when one comes)\n");
    }
    (void)execute("/coreinit");
    fail("could not start /coreinit");
}
