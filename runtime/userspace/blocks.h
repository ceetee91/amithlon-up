/* SPDX-License-Identifier: GPL-2.0-only */
/* The disks of the machine, as /sys lists them, and what is on them: for
 * /init (diskinit.c), which gives some of them to the Amiga, and for the
 * installer (installer.c), which writes to one. Nothing here writes to a
 * disk. */
#ifndef AMITHLON_BLOCKS_H
#define AMITHLON_BLOCKS_H

#include "sys.h"
#include <linux/fcntl.h>

#ifndef S_IFBLK
#define S_IFBLK 0060000
#endif
#define PROBE_BYTES (68 * 1024) /* reaches the signatures looked for in filesystem() */
#define BLKROSET 0x125d
#define BLKSSZGET 0x1268

/* Reads a small file, without a trailing newline. Returns its length, or
 * -1 if it cannot be read.
 */
static inline long read_text(const char *path, char *text, unsigned long size)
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
static inline unsigned long device_number(unsigned long major, unsigned long minor)
{
    return ((major & 0xfffUL) << 8) | (minor & 0xffUL) | ((minor & ~0xffUL) << 12);
}

static inline unsigned long parse_number(const char **text)
{
    unsigned long number = 0;

    for (; **text >= '0' && **text <= '9'; ++*text)
        number = number * 10 + (unsigned long)(**text - '0');
    return number;
}

/* Copies the value of KEY= from the text of a uevent file. Returns 1 if the
 * key is there.
 */
static inline int uevent_value(const char *text, const char *key, char *value, unsigned long size)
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

struct block {
    char name[32];
    char disk[32];              /* a partition: the disk it is on */
    unsigned long device;       /* as mknod wants it */
    unsigned long sectors;      /* of 512 bytes */
    unsigned int partition;     /* its number; 0: a whole disk */
    char label[40], uuid[40];   /* a partition: PARTNAME and PARTUUID */
};

static struct block blocks[96];

static unsigned int block_count;

static unsigned char probe[PROBE_BYTES];

static inline unsigned int text_length(const char *text)
{
    unsigned int length = 0;

    while (text[length]) ++length;
    return length;
}

static inline int text_starts(const char *text, const char *start)
{
    while (*start && *text == *start) {
        ++text;
        ++start;
    }
    return !*start;
}

/* Removes spaces at both ends and replaces what a log line cannot carry. */
static inline void tidy(char *text)
{
    unsigned int start = 0, length = text_length(text), i;

    while (length && (text[length - 1] == ' ' || text[length - 1] == '\n')) --length;
    while (start < length && text[start] == ' ') ++start;
    for (i = 0; start + i < length; ++i)
        text[i] = text[start + i] < ' ' || text[start + i] > '~' ? '?' : text[start + i];
    text[i] = 0;
}

/* Reads an attribute of a block device from /sys, tidied; empty if it is
 * not there.
 */
static inline void attribute(const char *name, const char *file, char *text, unsigned long size)
{
    char path[160];

    (void)format(path, sizeof(path), "/sys/class/block/%s/%s", name, file);
    if (read_text(path, text, size) < 0)
        text[0] = 0;
    tidy(text);
}

static inline unsigned long attribute_number(const char *name, const char *file)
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
static inline unsigned int serials(const char *name, char found[3][64])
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
static inline void wwid(const char *name, char *text, unsigned long size)
{
    attribute(name, "wwid", text, size);
    if (!text[0])
        attribute(name, "device/wwid", text, size);
}

/* "ATA Samsung SSD 860", from what the kernel was told. */
static inline void model(const char *name, char *text, unsigned int size)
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

static inline void size_text(unsigned long sectors, char *text, unsigned int size)
{
    if (sectors >= 20480UL * 2048)
        (void)format(text, size, "%lu GiB", sectors / 2048 / 1024);
    else
        (void)format(text, size, "%lu MiB", sectors / 2048);
}

/* Fills "blocks" with the disks and partitions the kernel knows now. */
static inline void scan_blocks(void)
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
static inline int mounted(const struct block *block)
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

/* Reads the start of a device into "probe", through a node that exists only
 * for that long. Returns the number of bytes, or a negative error.
 */
static inline long probe_read(unsigned long device, unsigned int *block_size, int make_read_only)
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

static inline int same_bytes(const void *a, const void *b, unsigned long bytes)
{
    const unsigned char *x = a, *y = b;

    while (bytes && *x == *y) {
        ++x;
        ++y;
        --bytes;
    }
    return !bytes;
}

static inline int probe_has(unsigned long offset, const char *text)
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
static inline const char *filesystem(void)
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
static inline int fat(void)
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
static inline char contents(char *text, unsigned int size)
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

/* The same text, capital or small letters alike? */
static inline int same_letters(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b)
        if ((*a >= 'A' && *a <= 'Z' ? *a + 32 : *a) != (*b >= 'A' && *b <= 'Z' ? *b + 32 : *b))
            return 0;
    return *a == *b;
}

#endif
