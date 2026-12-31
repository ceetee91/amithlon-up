// SPDX-License-Identifier: GPL-2.0-only
/* /installer: puts Amithlon on a hard disk, brings one that is there up to
 * date, and changes its settings.
 *
 * /init (diskinit.c) starts it instead of the Amiga when the kernel command
 * line has amithlon.install=disk, =update or =settings, which three entries
 * of the boot menu have. The medium the PC was started from, a CD
 * or a stick, is mounted on /medium.
 *
 * What it makes of a disk, all of which it takes and erases:
 *
 *   block 0          GRUB's first 440 bytes, for a PC with a BIOS, and the
 *                    old kind of partition table that protects a GPT
 *   blocks 34-2047   partition 4, GRUB's core.img
 *   from 1 MiB       partition 1, FAT32: GRUB for UEFI, Linux, settings,
 *                    the Amiga's small boot disk, the image of the CD, the log
 *   behind it        partition 2, FAT32: PC0:, for exchanging files
 *   the rest         partition 3: the Amiga's disk, with a partition table
 *                    of the Amiga's own (RDB) inside, or empty for HDToolBox
 *
 * A PC has no tools to make these with here, so whatever is hard to make is
 * on the medium as a finished file, in amithlon/install (mkusb.py,
 * install_files()). This program writes the partition tables, copies, and
 * changes numbers. The Amiga's table comes out as mkdisk.py would write it
 * (regress.py, "installcheck").
 *
 * The order is such that a disk whose installation was cut off does not
 * start half a system: old tables are erased first, GRUB's code for the
 * BIOS and the program UEFI starts are written last, after everything that
 * was copied has been read back.
 *
 * An update (update_all()) finds the partition by our files in it, however
 * the disk is divided. It changes those files, and GRUB's code for a BIOS if
 * that is ours, and nothing else: all other partitions are not even mounted
 * for writing. New files are written beside the old ones and read back before any
 * of them takes the old one's place.
 *
 * A disk is opened with O_EXCL, which the kernel refuses for one that is
 * mounted or has a partition that is.
 *
 * amithlon.install_tty=ttyS0 shows the dialogs on the first serial line
 * instead of the screen.
 */
#include "sys.h"
#include <linux/kd.h>
#include <linux/keyboard.h>
#include <linux/mount.h>
#include <asm/statfs.h>
#include "blocks.h"
#include "tui.h"

#define MIB_BLOCKS 2048UL       /* of 512 bytes */
#define MAKE "/medium/amithlon/install/"
#define TARGET "/target"
#define PARTITION_START MIB_BLOCKS
#define CORE_BLOCK 34UL
#define CORE_BLOCKS 2014UL
#define TABLE_BLOCKS 34UL       /* the copy of the table at the end of the disk */
#define AMIGA_LEAST 256UL       /* MiB */
#define PFS3_MOST (100UL * 1024)        /* MiB a partition: beyond 104 GB pfs3aio calls it experimental */
#define CYLINDER (16UL * 63)
#define BLKRRPART 0x125f
#define BLKFLSBUF 0x1261
#define CDROMEJECT 0x5309
#define COPY_SIZE (1UL << 20)

static unsigned char buffer[COPY_SIZE] __attribute__((aligned(4096)));
static char failure[400];
static unsigned long system_mib, exchange_mib;

static struct block disk;
static int hdtoolbox, pfs3;
static unsigned long first_mib = 2048;          /* DH0: */

static int failed(const char *what, const char *name, long result)
{
    (void)format(failure, sizeof(failure), "%s%s%s (error %ld)", what, name[0] ? " " : "", name, -result);
    print("installer: %s\n", failure);
    return 0;
}

/* --- files ------------------------------------------------------------------------ */

static int write_at(long fd, const void *data, unsigned long length, unsigned long offset)
{
    const char *from = data;

    while (length) {
        long wrote = sys(__NR_pwrite64, fd, from, length, offset);

        if (wrote == -EINTR)
            continue;
        if (wrote <= 0)
            return failed("writing to the disk failed", "", wrote);
        from += wrote;
        offset += (unsigned long)wrote;
        length -= (unsigned long)wrote;
    }
    return 1;
}

static long read_full(long fd, void *data, unsigned long length, unsigned long offset)
{
    unsigned long have = 0;

    while (have < length) {
        long got = sys(__NR_pread64, fd, (char *)data + have, length - have, offset + have);

        if (got == -EINTR)
            continue;
        if (got < 0)
            return got;
        if (!got)
            break;
        have += (unsigned long)got;
    }
    return (long)have;
}

static unsigned int crc_table[256];

static unsigned int crc32(unsigned int crc, const void *data, unsigned long length)
{
    const unsigned char *byte = data;

    if (!crc_table[1])
        for (unsigned int i = 0; i < 256; ++i) {
            unsigned int value = i;

            for (int bit = 0; bit < 8; ++bit)
                value = value & 1 ? value >> 1 ^ 0xedb88320 : value >> 1;
            crc_table[i] = value;
        }
    crc = ~crc;
    while (length--)
        crc = crc_table[(crc ^ *byte++) & 255] ^ crc >> 8;
    return ~crc;
}

/* The size of a file, or 0 if it is not there. */
static unsigned long file_size(const char *path)
{
    long fd = sys(__NR_open, path, O_RDONLY), size;

    if (fd < 0)
        return 0;
    size = sys(__NR_lseek, fd, 0, 2 /* SEEK_END */);
    (void)sys(__NR_close, fd);
    return size > 0 ? (unsigned long)size : 0;
}

struct entry {
    unsigned long inode;
    long offset;
    unsigned short length;
    unsigned char type;
    char name[];
};

/* What is copied, found once: the names below /medium and their sizes. */
struct file {
    char name[180];
    unsigned long size;
    unsigned int crc;
    int directory;
    int staged;                 /* an update: it differs from the disk's */
};
static struct file files[3000];
static unsigned int file_count;
static unsigned long copy_bytes, copied;

static int with_install;        /* the disk updated has the installer's files too, as a stick has */

static int left_out(const char *name)
{
    static const char *const names[] = {"amithlon/install", "amithlon/cd.iso", "amithlon/work.hdf",
                                        "amithlon/grub/medium.cfg", "amithlon/log.txt"};

    for (unsigned int i = with_install ? 1 : 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (same_letters(name, names[i]))
            return 1;
    return text_starts(name, "amithlon/media-") || text_starts(name, "amithlon/log-") ||
           text_starts(name, "amithlon/logs/") || text_starts(name, "amithlon/shared/");
}

static int add_file(const char *name, unsigned long size, int directory)
{
    struct file *file = &files[file_count];

    if (file_count == sizeof(files) / sizeof(files[0]) || text_length(name) >= sizeof(file->name))
        return failed("too many files, or too long a name, on the install medium:", name, 0);
    (void)format(file->name, sizeof(file->name), "%s", name);
    file->size = size;
    file->directory = directory;
    ++file_count;
    copy_bytes += size;
    return 1;
}

/* The type from the directory's entry, 4 for a directory. A CD's file
 * system does not say (0), and then the file itself is asked. */
static int is_directory(const char *path, unsigned char type)
{
    long fd;

    if (type)
        return type == 4;
    fd = sys(__NR_open, path, O_RDONLY | O_DIRECTORY);
    if (fd < 0)
        return 0;
    (void)sys(__NR_close, fd);
    return 1;
}

/* Lists a directory below /medium, and then those found in it. */
static int find_files(const char *top)
{
    static char entries[8192];
    unsigned int at = file_count;

    if (!add_file(top, 0, 1))
        return 0;
    for (; at < file_count; ++at) {
        char path[256];
        long fd, size;

        if (!files[at].directory)
            continue;
        (void)format(path, sizeof(path), "/medium/%s", files[at].name);
        fd = sys(__NR_open, path, O_RDONLY | O_DIRECTORY);
        if (fd < 0)
            return failed("cannot read the directory", path, fd);
        while ((size = sys(__NR_getdents64, fd, entries, sizeof(entries))) > 0)
            for (long position = 0; position < size;) {
                const struct entry *entry = (const void *)(entries + position);
                char name[256];
                int directory;

                position += entry->length;
                if (entry->name[0] == '.' && (!entry->name[1] || (entry->name[1] == '.' && !entry->name[2])))
                    continue;
                (void)format(name, sizeof(name), "%s/%s", files[at].name, entry->name);
                if (left_out(name))
                    continue;
                (void)format(path, sizeof(path), "/medium/%s", name);
                directory = is_directory(path, entry->type);
                if (!add_file(name, directory ? 0 : file_size(path), directory)) {
                    (void)sys(__NR_close, fd);
                    return 0;
                }
            }
        (void)sys(__NR_close, fd);
        if (size < 0)
            return failed("cannot read the directory", files[at].name, size);
    }
    return 1;
}

static const char *progress_title = "Installing Amithlon";

/* Copies "size" bytes of a file or device into a new file. */
static int copy(const char *from, const char *to, unsigned long size, unsigned int *crc)
{
    long in = sys(__NR_open, from, O_RDONLY), out;
    unsigned long done = 0;
    int good = 1;

    *crc = 0;
    if (in < 0)
        return failed("cannot open", from, in);
    out = sys(__NR_open, to, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out < 0) {
        (void)sys(__NR_close, in);
        return failed("cannot make", to, out);
    }
    while (good && done < size) {
        unsigned long piece = size - done < COPY_SIZE ? size - done : COPY_SIZE;
        long got = read_full(in, buffer, piece, done);

        if (got != (long)piece) {
            good = failed("reading the install medium failed:", from, got < 0 ? got : -EIO);
            break;
        }
        *crc = crc32(*crc, buffer, piece);
        good = write_at(out, buffer, piece, done);
        done += piece;
        copied += piece;
        tui_progress(progress_title, "Copying the files", copied, copy_bytes);
    }
    if (good) {
        long result = sys(__NR_fsync, out);

        if (result)
            good = failed("writing failed:", to, result);
    }
    (void)sys(__NR_close, in);
    (void)sys(__NR_close, out);
    return good;
}

static int check_copy(const char *path, unsigned long size, unsigned int wanted)
{
    long fd = sys(__NR_open, path, O_RDONLY);
    unsigned long done = 0;
    unsigned int crc = 0;

    if (fd < 0)
        return failed("cannot open", path, fd);
    for (;;) {
        long got = read_full(fd, buffer, COPY_SIZE, done);

        if (got < 0) {
            (void)sys(__NR_close, fd);
            return failed("reading back failed:", path, got);
        }
        if (!got)
            break;
        crc = crc32(crc, buffer, (unsigned long)got);
        done += (unsigned long)got;
        copied += (unsigned long)got;
        tui_progress(progress_title, "Reading everything back", copied, copy_bytes);
    }
    (void)sys(__NR_close, fd);
    return (done == size && crc == wanted) || failed("this file is not on the disk as it was written:", path, -EIO);
}

/* --- the partition table ---------------------------------------------------------- */

static void put(unsigned char *to, unsigned long value, unsigned int bytes)
{
    while (bytes--) {
        *to++ = (unsigned char)value;
        value >>= 8;
    }
}

static unsigned long get(const unsigned char *from, unsigned int bytes)
{
    unsigned long value = 0;

    while (bytes--)
        value = value << 8 | from[bytes];
    return value;
}

struct part {
    unsigned char kind[16], ident[16];
    unsigned long start, blocks;
    const char *name;
};
static struct part parts[4];

static const unsigned char EFI_SYSTEM[16] = {0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11,
                                             0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b};
static const unsigned char BASIC_DATA[16] = {0xa2, 0xa0, 0xd0, 0xeb, 0xe5, 0xb9, 0x33, 0x44,
                                             0x87, 0xc0, 0x68, 0xb6, 0xb7, 0x26, 0x99, 0xc7};
static const unsigned char BIOS_BOOT[16] = {0x48, 0x61, 0x68, 0x21, 0x49, 0x64, 0x6f, 0x6e,
                                            0x74, 0x4e, 0x65, 0x65, 0x64, 0x45, 0x46, 0x49};
/* A type of our own, so that no other system takes the partition for one of
 * its own: 414D4947-4100-4F53-8D69-74686C6F6E00. */
static const unsigned char AMIGA_DISK[16] = {0x47, 0x49, 0x4d, 0x41, 0x00, 0x41, 0x53, 0x4f,
                                             0x8d, 0x69, 0x74, 0x68, 0x6c, 0x6f, 0x6e, 0x00};

static int random_ident(unsigned char *ident)
{
    long got = sys(__NR_getrandom, ident, 16, 0);

    ident[7] = (unsigned char)((ident[7] & 15) | 0x40);
    ident[8] = (unsigned char)((ident[8] & 63) | 0x80);
    return got == 16 || failed("no random numbers", "", got);
}

/* As Linux writes it: the first three groups are little-endian numbers. */
static void ident_text(const unsigned char *ident, char *text)
{
    static const unsigned char order[16] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};

    for (unsigned int i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            *text++ = '-';
        *text++ = "0123456789abcdef"[ident[order[i]] >> 4];
        *text++ = "0123456789abcdef"[ident[order[i]] & 15];
    }
    *text = 0;
}

static int plan_parts(void)
{
    unsigned long end = (disk.sectors - TABLE_BLOCKS) / MIB_BLOCKS * MIB_BLOCKS, at = PARTITION_START;

    memset(parts, 0, sizeof(parts));
    parts[0] = (struct part){.start = at, .blocks = system_mib * MIB_BLOCKS, .name = "AMITHLONHD"};
    at += parts[0].blocks;
    parts[1] = (struct part){.start = at, .blocks = exchange_mib * MIB_BLOCKS, .name = "AMIEXCHHD"};
    at += parts[1].blocks;
    if (end < at + AMIGA_LEAST * MIB_BLOCKS)
        return failed("the disk is too small", "", -ENOSPC);
    parts[2] = (struct part){.start = at, .blocks = end - at, .name = "AMIGAHD"};
    if (parts[2].blocks > 0xffffffffUL / MIB_BLOCKS * MIB_BLOCKS)
        parts[2].blocks = 0xffffffffUL / MIB_BLOCKS * MIB_BLOCKS;       /* 2 TiB: the Amiga counts in 32 bits */
    parts[3] = (struct part){.start = CORE_BLOCK, .blocks = CORE_BLOCKS, .name = "BIOSBOOT"};
    memcpy(parts[0].kind, EFI_SYSTEM, 16);
    memcpy(parts[1].kind, BASIC_DATA, 16);
    memcpy(parts[2].kind, AMIGA_DISK, 16);
    memcpy(parts[3].kind, BIOS_BOOT, 16);
    for (unsigned int i = 0; i < 4; ++i)
        if (!random_ident(parts[i].ident))
            return 0;
    return 1;
}

/* Block 0: the table that tells old programs the disk is taken, behind
 * GRUB's code if "code" is given. */
static void first_block(unsigned char *block, const unsigned char *code, int active)
{
    unsigned long behind = disk.sectors - 1;

    memset(block, 0, 512);
    if (code)
        memcpy(block, code, 440);
    block[446] = active ? 0x80 : 0;     /* some BIOSes start only such a disk; UEFI wants it 0 */
    block[448] = 2;
    block[450] = 0xee;
    block[451] = block[452] = block[453] = 0xff;
    put(block + 454, 1, 4);
    put(block + 458, behind > 0xffffffffUL ? 0xffffffffUL : behind, 4);
    block[510] = 0x55;
    block[511] = 0xaa;
}

static int write_table(long fd)
{
    static unsigned char entries[128 * 128];
    unsigned char header[512], block[512], ident[16];
    unsigned long last = disk.sectors - 1;
    unsigned int entries_crc;

    memset(entries, 0, sizeof(entries));
    for (unsigned int i = 0; i < 4; ++i) {
        unsigned char *entry = entries + 128 * i;

        memcpy(entry, parts[i].kind, 16);
        memcpy(entry + 16, parts[i].ident, 16);
        put(entry + 32, parts[i].start, 8);
        put(entry + 40, parts[i].start + parts[i].blocks - 1, 8);
        for (unsigned int n = 0; parts[i].name[n]; ++n)
            entry[56 + 2 * n] = (unsigned char)parts[i].name[n];
    }
    entries_crc = crc32(0, entries, sizeof(entries));
    if (!random_ident(ident))
        return 0;
    first_block(block, 0, 0);
    if (!write_at(fd, block, 512, 0))
        return 0;
    for (int copy_number = 1; copy_number >= 0; --copy_number) {        /* the one at the end first */
        unsigned long here = copy_number ? last : 1, table = copy_number ? last - 32 : 2;

        memset(header, 0, sizeof(header));
        memcpy(header, "EFI PART", 8);
        put(header + 8, 0x10000, 4);
        put(header + 12, 92, 4);
        put(header + 24, here, 8);
        put(header + 32, copy_number ? 1 : last, 8);
        put(header + 40, TABLE_BLOCKS, 8);
        put(header + 48, last - TABLE_BLOCKS + 1, 8);
        memcpy(header + 56, ident, 16);
        put(header + 72, table, 8);
        put(header + 80, 128, 4);
        put(header + 84, 128, 4);
        put(header + 88, entries_crc, 4);
        put(header + 16, crc32(0, header, 92), 4);
        if (!write_at(fd, entries, sizeof(entries), table * 512) || !write_at(fd, header, 512, here * 512))
            return 0;
    }
    return 1;
}

/* A finished file from the medium to a place on the disk. */
static int write_image(long fd, const char *path, unsigned long block, unsigned long most)
{
    unsigned long size = file_size(path), done = 0;
    long in = sys(__NR_open, path, O_RDONLY);
    int good = 1;

    if (in < 0 || !size || size > most * 512)
        good = failed("the install medium lacks a good", path, in < 0 ? in : -EIO);
    while (good && done < size) {
        long got = read_full(in, buffer, COPY_SIZE, done);

        if (got <= 0)
            good = failed("reading the install medium failed:", path, got ? got : -EIO);
        else
            good = write_at(fd, buffer, (unsigned long)got, block * 512 + done);
        done += got > 0 ? (unsigned long)got : 0;
    }
    if (in >= 0)
        (void)sys(__NR_close, in);
    return good;
}

/* --- the Amiga's partition table -------------------------------------------------- */

static void put_long(unsigned char *block, unsigned int index, unsigned long value)
{
    for (unsigned int i = 0; i < 4; ++i)
        block[4 * index + i] = (unsigned char)(value >> (24 - 8 * i));
}

static unsigned long get_long(const unsigned char *block, unsigned int index)
{
    return (unsigned long)block[4 * index] << 24 | (unsigned long)block[4 * index + 1] << 16 |
           (unsigned long)block[4 * index + 2] << 8 | block[4 * index + 3];
}

static void seal(unsigned char *block)
{
    unsigned long sum = 0;

    put_long(block, 2, 0);
    for (unsigned int i = 0; i < 64; ++i)
        sum += get_long(block, i);
    put_long(block, 2, (0UL - sum) & 0xffffffff);
}

/* The sizes of DH0:, DH1:, ... in cylinders, as mkdisk.py --parts would
 * have them: whole MiB rounded down to cylinders, the last takes the rest.
 * Returns how many there are. */
static unsigned int amiga_parts(unsigned long mib, unsigned long *cylinders)
{
    unsigned long rest = mib * MIB_BLOCKS / CYLINDER - 2, first = first_mib * MIB_BLOCKS / CYLINDER;
    unsigned long most = PFS3_MOST * MIB_BLOCKS / CYLINDER;
    unsigned int count = 0;

    if (first && first + 64 * MIB_BLOCKS / CYLINDER < rest) {
        cylinders[count++] = first;
        rest -= first;
    }
    while (pfs3 && rest > most && count < 31) {
        cylinders[count++] = most;
        rest -= most;
    }
    cylinders[count++] = rest;
    return count;
}

/* Fills the template, a small disk with one partition, in for this one. */
static int write_rdb(long fd)
{
    static unsigned char image[256 * 1024], block[512], others[31][512];
    const char *path = pfs3 ? MAKE "pfs3.rdb" : MAKE "ffs.rdb";
    unsigned long sizes[32], mib = parts[2].blocks / MIB_BLOCKS, cylinders = mib * MIB_BLOCKS / CYLINDER, start = 2;
    unsigned long after, base = parts[2].start * 512;
    unsigned int count = amiga_parts(mib, sizes);
    long in = sys(__NR_open, path, O_RDONLY), length;

    length = in < 0 ? in : read_full(in, image, sizeof(image), 0);
    if (in >= 0)
        (void)sys(__NR_close, in);
    if (length < 4096 || get_long(image, 0) != 0x5244534b || get_long(image + 512, 0) != 0x50415254)
        return failed("the install medium lacks a good", path, length < 0 ? length : -EIO);
    after = get_long(image, 38) + 1;
    put_long(image, 16, cylinders);
    put_long(image, 20, cylinders);
    put_long(image, 24, cylinders);
    put_long(image, 25, cylinders);
    put_long(image, 35, cylinders - 1);
    if (count > 1)
        put_long(image, 38, after + count - 2);
    if (get_long(image, 38) > get_long(image, 33))
        return failed("too many Amiga partitions", "", -ENOSPC);
    seal(image);
    memcpy(block, image + 512, 512);
    for (unsigned int i = 0; i < count; ++i) {
        char name[8];
        unsigned int letters = format(name, sizeof(name), "DH%u", i);

        put_long(block, 4, i + 1 < count ? after + i : 0xffffffff);
        for (unsigned int n = 0; n < 32; ++n)
            block[36 + n] = n == 0 ? (unsigned char)letters : n <= letters ? (unsigned char)name[n - 1] : 0;
        put_long(block, 41, start);
        put_long(block, 42, start + sizes[i] - 1);
        if (i) {                        /* only DH0: is one to start from */
            put_long(block, 5, 0);
            put_long(block, 47, 0xffffff80);
        }
        start += sizes[i];
        seal(block);
        if (i == 0)
            memcpy(image + 512, block, 512);
        else
            memcpy(others[i - 1], block, 512);
    }
    /* The template first: it ends in zeros, where the others go. */
    return write_at(fd, image, (unsigned long)length, base) &&
           (count == 1 || write_at(fd, others, (count - 1) * 512UL, base + after * 512));
}

/* --- settings --------------------------------------------------------------------- */

struct settings {
    char pool[8], zone[80], boot[8], options[300];              /* options.txt */
    char timeout[8], screen[16], kernel[300];                   /* boot.cfg */
    char ssid[40], password[80], country[4];                    /* wifi.txt */
};
static struct settings settings;
static char text[16384], fresh[20000];

/* If "line" is KEY=VALUE for this key, copies the value, without quotes. */
static int value_of(const char *line, unsigned int length, const char *key, char *value, unsigned int size)
{
    unsigned int at = 0, used = 0;

    while (key[at] && at < length && line[at] == key[at]) ++at;
    if (key[at] || at >= length || line[at] != '=')
        return 0;
    ++at;
    if (at + 1 < length && (line[at] == '"' || line[at] == '\'') && line[length - 1] == line[at]) {
        ++at;
        --length;
    }
    while (at < length && used + 1 < size)
        value[used++] = line[at++];
    value[used] = 0;
    return 1;
}

static const char *next_line(const char *line, unsigned int *length)
{
    unsigned int end = 0;

    while (line[end] && line[end] != '\n') ++end;
    *length = end;
    while (*length && (line[*length - 1] == '\r' || line[*length - 1] == ' ')) --*length;
    return line[end] ? line + end + 1 : line + end;
}

static void settings_read(const char *root)
{
    const char *line, *next;
    char path[96];
    unsigned int length;

    memset(&settings, 0, sizeof(settings));
    (void)format(path, sizeof(path), "%s/amithlon/options.txt", root);
    if (read_text(path, text, sizeof(text)) > 0)
        for (line = text; *line; line = next) {
            next = next_line(line, &length);
            if (line[0] == '#')
                continue;
            for (unsigned int at = 0; at < length;) {
                unsigned int end = at, used = text_length(settings.options);

                while (end < length && line[end] != ' ' && line[end] != '\t') ++end;
                if (end > at && !value_of(line + at, end - at, "amithlon.pool", settings.pool, sizeof(settings.pool)) &&
                    !value_of(line + at, end - at, "amithlon.timezone", settings.zone, sizeof(settings.zone)) &&
                    !value_of(line + at, end - at, "amithlon.boot", settings.boot, sizeof(settings.boot)) &&
                    used + end - at + 2 < sizeof(settings.options)) {
                    if (used)
                        settings.options[used++] = ' ';
                    memcpy(settings.options + used, line + at, end - at);
                    settings.options[used + end - at] = 0;
                }
                at = end + 1;
            }
        }
    (void)format(path, sizeof(path), "%s/amithlon/boot.cfg", root);
    if (read_text(path, text, sizeof(text)) > 0)
        for (line = text; *line; line = next) {
            next = next_line(line, &length);
            (void)(value_of(line, length, "menu_timeout", settings.timeout, sizeof(settings.timeout)) ||
                   value_of(line, length, "screen_mode", settings.screen, sizeof(settings.screen)) ||
                   value_of(line, length, "kernel_options", settings.kernel, sizeof(settings.kernel)));
        }
    (void)format(path, sizeof(path), "%s/amithlon/wifi.txt", root);
    if (read_text(path, text, sizeof(text)) > 0)
        for (line = text; *line; line = next) {
            next = next_line(line, &length);
            (void)(value_of(line, length, "ssid", settings.ssid, sizeof(settings.ssid)) ||
                   value_of(line, length, "password", settings.password, sizeof(settings.password)) ||
                   value_of(line, length, "country", settings.country, sizeof(settings.country)));
        }
}

static unsigned int fresh_used;

__attribute__((format(printf, 1, 2)))
static void add_text(const char *what, ...)
{
    va_list arguments;

    va_start(arguments, what);
    fresh_used += format_list(fresh + fresh_used, (unsigned int)sizeof(fresh) - fresh_used, what, arguments);
    va_end(arguments);
}

/* Starts the new text of a settings file with the old one's lines, but
 * for those these settings are in: of options.txt all that are not
 * comments, of the others the lines with the keys. */
static void keep_lines(const char *path, const char *const *keys)
{
    const char *next;
    unsigned int length;
    char ignored[4];

    fresh_used = 0;
    if (read_text(path, text, sizeof(text)) <= 0)
        return;
    for (const char *line = text; *line; line = next) {
        int drop = !keys && line[0] != '#';

        next = next_line(line, &length);
        for (const char *const *key = keys; key && *key; ++key)
            drop |= value_of(line, length, *key, ignored, sizeof(ignored));
        if (drop)
            continue;
        for (unsigned int i = 0; i < length && fresh_used + 3 < sizeof(fresh); ++i)
            fresh[fresh_used++] = line[i];
        fresh[fresh_used] = 0;
        add_text("\r\n");
    }
}

static int write_file(const char *path)
{
    char beside[120];
    long fd, result;

    (void)format(beside, sizeof(beside), "%s.new", path);
    fd = sys(__NR_open, beside, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return failed("cannot write", path, fd);
    if (!write_at(fd, fresh, fresh_used, 0)) {
        (void)sys(__NR_close, fd);
        return 0;
    }
    result = sys(__NR_fsync, fd);
    (void)sys(__NR_close, fd);
    if (!result)
        result = sys(__NR_rename, beside, path);
    return !result || failed("cannot write", path, result);
}

static int settings_write(const char *root)
{
    static const char *const boot_keys[] = {"menu_timeout", "screen_mode", "kernel_options", 0};
    static const char *const wifi_keys[] = {"ssid", "password", "country", 0};
    char path[96];

    (void)format(path, sizeof(path), "%s/amithlon/options.txt", root);
    keep_lines(path, 0);
    if (settings.pool[0])
        add_text("amithlon.pool=%s\r\n", settings.pool);
    if (settings.zone[0])
        add_text("amithlon.timezone=%s\r\n", settings.zone);
    if (settings.boot[0])
        add_text("amithlon.boot=%s\r\n", settings.boot);
    if (settings.options[0])
        add_text("%s\r\n", settings.options);
    if (!write_file(path))
        return 0;
    (void)format(path, sizeof(path), "%s/amithlon/boot.cfg", root);
    keep_lines(path, boot_keys);
    /* GRUB reads this one: line ends of one character. */
    for (unsigned int from = 0, to = 0; from <= fresh_used; ++from)
        if (fresh[from] != '\r')
            fresh[to++] = fresh[from];
    fresh_used = text_length(fresh);
    if (settings.timeout[0])
        add_text("menu_timeout=%s\n", settings.timeout);
    if (settings.screen[0])
        add_text("screen_mode=%s\n", settings.screen);
    if (settings.kernel[0])
        add_text("kernel_options=\"%s\"\n", settings.kernel);
    if (!write_file(path))
        return 0;
    (void)format(path, sizeof(path), "%s/amithlon/wifi.txt", root);
    keep_lines(path, wifi_keys);
    add_text("ssid=\"%s\"\r\npassword=\"%s\"\r\ncountry=%s\r\n", settings.ssid, settings.password, settings.country);
    if (!settings.ssid[0]) {            /* as the file came, for whoever edits it by hand */
        keep_lines(path, wifi_keys);
        add_text("ssid=\r\npassword=\r\ncountry=%s\r\n", settings.country);
    }
    return write_file(path);
}

struct choice {
    const char *value, *text;
};

static void choose(const char *name, const char *title, const char *about, const struct choice *choices, int count,
                   char *value, unsigned int size)
{
    static struct tui_item items[24];
    int at = 0;

    for (int i = 0; i < count; ++i) {
        memset(&items[i], 0, sizeof(items[i]));
        (void)format(items[i].text, sizeof(items[i].text), "%s", choices[i].text);
        if (text_equal(choices[i].value, value))
            at = i;
    }
    at = tui_list(name, title, about, items, count, at);
    if (at >= 0)
        (void)format(value, size, "%s", choices[at].value);
}
#define CHOOSE(name, title, about, choices, value) \
    choose(name, title, about, choices, (int)(sizeof(choices) / sizeof(choices[0])), value, sizeof(value))

static const struct choice pools[] = {
    {"", "As the medium was made (256 MB)"}, {"64", "64 MB"}, {"128", "128 MB"}, {"256", "256 MB"},
    {"512", "512 MB"}};
static const struct choice zones[] = {
    {"", "As the medium was made"}, {"UTC0", "UTC, no summer time"},
    {"GMT0BST,M3.5.0/1,M10.5.0", "Britain, Ireland, Portugal"},
    {"CET-1CEST,M3.5.0,M10.5.0/3", "Central Europe (Berlin, Paris, Madrid, Rome, Warsaw, Stockholm)"},
    {"EET-2EEST,M3.5.0/3,M10.5.0/4", "Eastern Europe (Athens, Helsinki, Bucharest, Kyiv)"},
    {"<+03>-3", "Istanbul, Moscow"}, {"IST-5:30", "India"}, {"CST-8", "China, Singapore, Western Australia"},
    {"JST-9", "Japan, Korea"}, {"AEST-10AEDT,M10.1.0,M4.1.0/3", "Sydney, Melbourne"},
    {"NZST-12NZDT,M9.5.0,M4.1.0/3", "New Zealand"}, {"<-03>3", "Buenos Aires, Sao Paulo"},
    {"EST5EDT,M3.2.0,M11.1.0", "US and Canada, Eastern"}, {"CST6CDT,M3.2.0,M11.1.0", "US and Canada, Central"},
    {"MST7MDT,M3.2.0,M11.1.0", "US and Canada, Mountain"}, {"PST8PDT,M3.2.0,M11.1.0", "US and Canada, Pacific"}};
static const struct choice screens[] = {
    {"", "The monitor's own (as it comes up)"}, {"800x600", "800x600"}, {"1024x768", "1024x768"},
    {"1280x720", "1280x720"}, {"1280x800", "1280x800"}, {"1280x1024", "1280x1024"}, {"1366x768", "1366x768"},
    {"1440x900", "1440x900"}, {"1600x900", "1600x900"}, {"1680x1050", "1680x1050"}, {"1920x1080", "1920x1080"},
    {"1920x1200", "1920x1200"}};
static const struct choice waits[] = {
    {"", "3 seconds (as the medium was made)"}, {"0", "not at all"}, {"1", "1 second"}, {"5", "5 seconds"},
    {"10", "10 seconds"}, {"30", "30 seconds"}, {"-1", "until a key is pressed"}};
static const struct choice boots[] = {
    {"", "By itself: the hard disk once AmigaOS is on it, the CD's Workbench until then"},
    {"disk", "Always the hard disk"}, {"live", "Always the CD's small Workbench"}};

static const char *shown(const struct choice *choices, unsigned int count, const char *value)
{
    for (unsigned int i = 0; i < count; ++i)
        if (text_equal(choices[i].value, value))
            return choices[i].text;
    return value;
}
#define SHOWN(choices, value) shown(choices, (unsigned int)(sizeof(choices) / sizeof(choices[0])), value)

/* The settings, one to a line. Returns 1 for going on, 0 for Esc. */
static int settings_screen(int installed)
{
    static struct tui_item items[9];
    int at = 0;

    for (;;) {
        static const char *const notes[9] = {
            "Go on with these.",
            "How much memory the Amiga has, beside its chip memory.",
            "For the Amiga's clock.",
            "The resolution of the screen. Choose one only if the picture is wrong.",
            "The network to join when no cable is plugged in.",
            "How long the boot menu waits before Amithlon starts by itself.",
            "What the Amiga starts from.",
            "Options of Amithlon, amithlon.NAME=VALUE; README.txt on the disk lists them.",
            "Options of Linux itself, for hardware that needs one.",
        };
        memset(items, 0, sizeof(items));
        (void)format(items[0].text, 100, "%s", installed ? "Save and restart" : "Continue");
        (void)format(items[1].text, 100, "Amiga memory      %s", SHOWN(pools, settings.pool));
        (void)format(items[2].text, 100, "Time zone         %s", SHOWN(zones, settings.zone));
        (void)format(items[3].text, 100, "Screen            %s", SHOWN(screens, settings.screen));
        (void)format(items[4].text, 100, "Wireless network  %s", settings.ssid[0] ? settings.ssid : "none");
        (void)format(items[5].text, 100, "Boot menu waits   %s", SHOWN(waits, settings.timeout));
        (void)format(items[6].text, 100, "Amiga starts from %s", SHOWN(boots, settings.boot));
        (void)format(items[7].text, 100, "More options      %s", settings.options[0] ? settings.options : "none");
        (void)format(items[8].text, 100, "Linux options     %s", settings.kernel[0] ? settings.kernel : "none");
        for (int i = 0; i < 9; ++i)
            (void)format(items[i].note, sizeof(items[i].note), "%s", notes[i]);
        at = tui_list("settings", installed ? "Settings" : "Options",
                      installed ? "Nothing is written before you choose \"Save and restart\"." :
                      "Everything here has a value that works. It can be changed later, in the boot menu's "
                      "\"Settings\".", items, 9, at);
        switch (at) {
        case -1: return 0;
        case 0: return 1;
        case 1: CHOOSE("memory", "Amiga memory", "", pools, settings.pool); break;
        case 2: CHOOSE("zone", "Time zone", "", zones, settings.zone); break;
        case 3: CHOOSE("screen", "Screen", "", screens, settings.screen); break;
        case 4:
            if (tui_input("ssid", "Wireless network", "The network's name, exactly as the access point has it. "
                          "Empty: none.", settings.ssid, 33, "\"") && settings.ssid[0] &&
                tui_input("password", "Wireless network", "Its passphrase. It is stored on the disk as you type it.",
                          settings.password, 64, "\""))
                (void)tui_input("country", "Wireless network", "The country, two capital letters (DE, ES, US). "
                                "It may be left empty.", settings.country, 3, "\"");
            break;
        case 5: CHOOSE("wait", "Boot menu", "", waits, settings.timeout); break;
        case 6: CHOOSE("from", "What the Amiga starts from", "", boots, settings.boot); break;
        case 7:
            (void)tui_input("options", "More options", "Options that begin with amithlon., with spaces between them.",
                            settings.options, sizeof(settings.options), "#");
            break;
        case 8:
            (void)tui_input("kernel", "Linux options", "With spaces between them, as on the kernel command line.",
                            settings.kernel, sizeof(settings.kernel), "\"$`\\");
            break;
        }
    }
}

/* --- the keyboard ----------------------------------------------------------------- */

/* Linux's console has an American keyboard. For the text fields here the
 * keys that others have elsewhere are changed: key code, then what the key
 * gives alone, with Shift and with AltGr; a space is nothing. Only what
 * ASCII has. */
struct key {
    unsigned char code;
    char gives[4];
};
static const struct key keys_uk[] = {{3, "2\" "}, {4, "3  "}, {40, "'@ "}, {41, "`  "}, {43, "#~ "}, {86, "\\| "}, {0, ""}};
static const struct key keys_de[] = {
    {3, "2\" "}, {4, "3  "}, {7, "6& "}, {8, "7/{"}, {9, "8(["}, {10, "9)]"}, {11, "0=}"}, {12, " ?\\"}, {13, "   "},
    {16, "qQ@"}, {21, "zZ "}, {26, "   "}, {27, "+*~"}, {39, "   "}, {40, "   "}, {41, "^  "}, {43, "#' "},
    {44, "yY "}, {51, ",; "}, {52, ".: "}, {53, "-_ "}, {86, "<>|"}, {0, ""}};
static const struct key keys_fr[] = {
    {2, "&1 "}, {3, " 2~"}, {4, "\"3#"}, {5, "'4{"}, {6, "(5["}, {7, "-6|"}, {8, " 7`"}, {9, "_8\\"}, {10, " 9^"},
    {11, " 0@"}, {12, ") ]"}, {13, "=+}"}, {16, "aA "}, {17, "zZ "}, {26, "^  "}, {27, "$  "}, {30, "qQ "},
    {39, "mM "}, {40, " % "}, {41, "   "}, {43, "*  "}, {44, "wW "}, {50, ",? "}, {51, ";. "}, {52, ":/ "},
    {53, "!  "}, {86, "<> "}, {0, ""}};
static const struct key keys_es[] = {
    {2, "1!|"}, {3, "2\"@"}, {4, "3 #"}, {5, "4$~"}, {7, "6& "}, {8, "7/ "}, {9, "8( "}, {10, "9) "}, {11, "0= "},
    {12, "'? "}, {13, "   "}, {26, "`^["}, {27, "+*]"}, {39, "   "}, {40, "  {"}, {41, "  \\"}, {43, "  }"},
    {51, ",; "}, {52, ".: "}, {53, "-_ "}, {86, "<> "}, {0, ""}};
static const struct key keys_it[] = {
    {3, "2\" "}, {4, "3  "}, {7, "6& "}, {8, "7/ "}, {9, "8( "}, {10, "9) "}, {11, "0= "}, {12, "'? "}, {13, " ^ "},
    {26, "  ["}, {27, "+*]"}, {39, "  @"}, {40, "  #"}, {41, "\\| "}, {43, "   "}, {51, ",; "}, {52, ".: "},
    {53, "-_ "}, {86, "<> "}, {0, ""}};

static void keyboard_set(const struct key *keys)
{
    for (; keys && keys->code; ++keys)
        for (unsigned int table = 0; table < 3; ++table) {
            char letter = keys->gives[table];
            struct kbentry entry = {(unsigned char)table, keys->code, K_HOLE};

            if ((letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z'))
                entry.kb_value = (unsigned short)K(KT_LETTER, letter);
            else if (letter != ' ')
                entry.kb_value = (unsigned short)K(KT_LATIN, letter);
            (void)sys(__NR_ioctl, tui, KDSKBENT, &entry);
        }
}

static int keyboard_screen(void)
{
    static const struct { const char *name; const struct key *keys; } layouts[] = {
        {"American", 0}, {"British", keys_uk}, {"German", keys_de}, {"French", keys_fr}, {"Spanish", keys_es},
        {"Italian", keys_it}};
    static struct tui_item items[6];
    int at;

    for (int i = 0; i < 6; ++i)
        (void)format(items[i].text, sizeof(items[i].text), "%s", layouts[i].name);
    at = tui_list("keyboard", "Keyboard", "Welcome. This program puts Amithlon on a hard disk of this PC, which "
                  "is ERASED for it, and which the PC then starts by itself. Nothing is written before you have "
                  "seen what will happen and typed a word to confirm it. Esc goes back at any time.\n\n"
                  "Your keyboard, for what you type here (AmigaOS has its own setting):", items, 6, 0);
    if (at > 0)
        keyboard_set(layouts[at].keys);
    return at >= 0;
}

/* --- the dialogs of the installation ---------------------------------------------- */

static unsigned long least_mib(void)
{
    return 1 + system_mib + exchange_mib + AMIGA_LEAST + 1;
}

/* Whether a disk can be installed on, and what is on it. */
static int disk_item(const struct block *block, struct tui_item *item)
{
    char name[100], size[24], number[3][64], on_it[160];
    const char *reason = 0;
    unsigned int bytes = 0, partitions = 0;
    int busy = mounted(block);

    memset(item, 0, sizeof(*item));
    number[0][0] = 0;
    model(block->name, name, sizeof(name));
    size_text(block->sectors, size, sizeof(size));
    (void)serials(block->name, number);
    (void)format(item->text, sizeof(item->text), "%s, %s%s%s (%s)", name, size, number[0][0] ? ", serial " : "",
                 number[0], block->name);
    for (unsigned int i = 0; i < block_count; ++i)
        if (blocks[i].partition && text_equal(blocks[i].disk, block->name)) {
            ++partitions;
            busy |= mounted(&blocks[i]);
        }
    if (!block->sectors)
        reason = "there is no medium in it";
    else if (busy)
        reason = "this PC was started from it";
    else if (attribute_number(block->name, "ro"))
        reason = "it is write-protected";
    else if (probe_read(block->device, &bytes, 0) < 0)
        reason = "it cannot be read";
    else if (bytes != 512)
        reason = "its blocks are not of 512 bytes, which Amithlon does not support";
    else if (block->sectors < least_mib() * MIB_BLOCKS)
        reason = "it is too small";
    if (reason) {
        item->off = 1;
        (void)format(item->note, sizeof(item->note), "Not possible: %s.", reason);
        return 0;
    }
    (void)contents(on_it, sizeof(on_it));
    if (partitions)
        (void)format(item->note, sizeof(item->note), "On it now: %u partition%s, %s.", partitions,
                     partitions > 1 ? "s" : "", on_it);
    else
        (void)format(item->note, sizeof(item->note), "On it now: %s.", on_it);
    return 1;
}

static int disk_screen(void)
{
    static struct tui_item items[32];
    static struct block found[32];
    int count = 0, usable = 0, at = -1;
    char about[300];

    scan_blocks();
    for (unsigned int i = 0; i < block_count && count < 31; ++i)
        if (!blocks[i].partition) {
            found[count] = blocks[i];
            if (disk_item(&blocks[i], &items[count])) {
                ++usable;
                if (at < 0)
                    at = count;
            }
            ++count;
        }
    if (!usable) {
        memset(&items[count], 0, sizeof(items[count]));
        (void)format(items[count].text, 100, "Look again");
        found[count].name[0] = 0;
        at = count++;
    }
    (void)format(about, sizeof(about), "The disk to install on. ALL of it will be erased, whatever is on it.%s"
                 " It needs at least %lu MiB.", usable ? "" : " NONE THAT CAN BE USED WAS FOUND.", least_mib());
    at = tui_list("disk", "Disk", about, items, count, at);
    if (at < 0)
        return 0;
    if (!found[at].name[0])
        return disk_screen();
    disk = found[at];
    return plan_parts() || (tui_message("error", "This disk cannot be used", failure, 1), 0);
}

static int amiga_screen(void)
{
    static struct tui_item items[3], sizes[6];
    static const unsigned long mib[6] = {512, 1024, 2048, 4096, 8192, 0};
    unsigned long room = parts[2].blocks / MIB_BLOCKS;
    int with_pfs3 = file_size(MAKE "pfs3.rdb") > 0, at, count = 0;
    char about[300], size[24];

    memset(items, 0, sizeof(items));
    (void)format(items[0].text, 100, "Prepared, Fast File System (FFS 45.9)");
    (void)format(items[0].note, 120, "The file system of AmigaOS 3.9. You only format the partitions.");
    (void)format(items[1].text, 100, "Prepared, Professional File System (PFS3, pfs3aio 19.2)");
    (void)format(items[1].note, 120, "%s", with_pfs3 ? "Quicker with many files, and no long check after a crash. "
                 "You only format the partitions." : "Not on this install medium.");
    items[1].off = !with_pfs3;
    (void)format(items[2].text, 100, "Empty: I partition it with HDToolBox");
    (void)format(items[2].note, 120, "As in 2001. HDToolBox finds an empty disk, unit 0 of amithlon.device.");
    size_text(parts[2].blocks, size, sizeof(size));
    (void)format(about, sizeof(about), "The Amiga gets %s of this disk, as a hard disk of its own. How should it be "
                 "made ready?", size);
    at = tui_list("amiga", "The Amiga's disk", about, items, 3, hdtoolbox ? 2 : pfs3 ? 1 : 0);
    if (at < 0)
        return 0;
    hdtoolbox = at == 2;
    pfs3 = at == 1;
    if (hdtoolbox)
        return 1;
    memset(sizes, 0, sizeof(sizes));
    at = 0;
    for (unsigned int i = 0; i < 6; ++i) {
        if (mib[i] && mib[i] + 128 > room)
            continue;
        if (!mib[i] && pfs3 && room > PFS3_MOST)
            continue;
        if (mib[i])
            size_text(mib[i] * MIB_BLOCKS, size, sizeof(size));
        (void)format(sizes[count].text, 100, mib[i] ? "DH0: %s, the rest as DH1:" : "DH0: all of it%s",
                     mib[i] ? size : "");
        if (mib[i] == first_mib)
            at = count;
        sizes[count++].off = 0;
    }
    if (count == 1) {
        first_mib = 0;
        return 1;
    }
    at = tui_list("size", "The Amiga's disk", "DH0: is for AmigaOS, the others for your programs and files.", sizes,
                  count, at);
    if (at < 0)
        return amiga_screen();
    for (unsigned int i = 0; i < 6; ++i) {
        if ((mib[i] && mib[i] + 128 > room) || (!mib[i] && pfs3 && room > PFS3_MOST))
            continue;
        if (!at--)
            first_mib = mib[i];
    }
    return 1;
}

/* The CD: a file on a stick, or the medium itself. */
static char cd_source[64];
static unsigned long cd_size;

static void find_cd(void)
{
    unsigned char head[2048];
    long fd;

    cd_size = file_size("/medium/amithlon/cd.iso");
    (void)format(cd_source, sizeof(cd_source), "/medium/amithlon/cd.iso");
    if (cd_size)
        return;
    /* /init left this node for the medium it mounted if that is an image
     * of the CD. Its size is in its first descriptor. */
    (void)format(cd_source, sizeof(cd_source), "/medium-device");
    fd = sys(__NR_open, cd_source, O_RDONLY);
    if (fd < 0)
        return;
    if (read_full(fd, head, sizeof(head), 32768) == (long)sizeof(head) && same_bytes(head + 1, "CD001", 5))
        cd_size = get(head + 80, 4) * 2048;
    (void)sys(__NR_close, fd);
}

static int summary_screen(void)
{
    struct tui_item item;
    char what[1200], word[16] = "", amiga[200], size[24];
    unsigned long sizes[32];
    unsigned int count = amiga_parts(parts[2].blocks / MIB_BLOCKS, sizes);

    (void)disk_item(&disk, &item);
    size_text(parts[2].blocks, size, sizeof(size));
    if (hdtoolbox)
        (void)format(amiga, sizeof(amiga), "the Amiga's disk, %s, empty for HDToolBox", size);
    else
        (void)format(amiga, sizeof(amiga), "the Amiga's disk, %s: %u partition%s, DH0:%s%s, %s", size, count,
                     count > 1 ? "s" : "", count > 1 ? " to DH" : "",
                     count > 1 ? (char[]){(char)('0' + (count - 1) / 10), (char)('0' + (count - 1) % 10), ':', 0} +
                     (count <= 10) : "", pfs3 ? "PFS3" : "FFS");
    (void)format(what, sizeof(what), "This disk will be ERASED:\n\n  %s\n  %s\n\nand will get\n\n"
                 "  Amithlon, %lu MiB%s\n  a FAT32 drive for exchanging files with other computers, %lu MiB\n  %s\n\n"
                 "To erase it and install, type DELETE in capital letters.", item.text, item.note, system_mib,
                 cd_size ? ", with a copy of the CD" : " (this medium has no copy of the CD)", exchange_mib, amiga);
    for (;;) {
        if (!tui_input("confirm", "Is this right?", what, word, sizeof(word), ""))
            return 0;
        if (text_equal(word, "DELETE"))
            return 1;
        if (!tui_message("wrong", "Nothing was written", "That was not DELETE.", 0))
            return 0;
        word[0] = 0;
    }
}

/* --- doing it --------------------------------------------------------------------- */

static int same_disk(void)
{
    struct block was = disk;

    scan_blocks();
    for (unsigned int i = 0; i < block_count; ++i)
        if (text_equal(blocks[i].name, was.name) && blocks[i].device == was.device && !blocks[i].partition)
            return blocks[i].sectors == was.sectors;
    return 0;
}

/* Waits for the kernel to have partition "number" and makes a node for it. */
static int partition_node(unsigned int number, const char *node)
{
    for (int tries = 0; tries < 50; ++tries) {
        scan_blocks();
        for (unsigned int i = 0; i < block_count; ++i)
            if (blocks[i].partition == number && text_equal(blocks[i].disk, disk.name) &&
                blocks[i].sectors == parts[number - 1].blocks) {
                (void)sys(__NR_unlink, node);
                return !sys(__NR_mknod, node, S_IFBLK | 0600, blocks[i].device);
            }
        sleep_ms(200);
    }
    return failed("the new partitions did not appear", "", -ENODEV);
}

static int mount_target(unsigned long flags)
{
    long result = sys(__NR_mount, "/target-partition", TARGET, "vfat", flags | MS_NODEV | MS_NOSUID | MS_NOEXEC,
                      "umask=077,utf8=1");

    return !result || failed("the new file system cannot be mounted", "", result);
}

/* For reading back from the disk itself, not from memory: mounted anew. */
static int mount_again(void)
{
    long fd;

    if (sys(__NR_umount2, TARGET, 0))
        return failed("the disk's file system cannot be closed", "", -EBUSY);
    sys(__NR_sync);
    fd = sys(__NR_open, "/target-partition", O_RDONLY);
    if (fd >= 0) {
        (void)sys(__NR_ioctl, fd, BLKFLSBUF, 0);
        (void)sys(__NR_close, fd);
    }
    return mount_target(MS_RDONLY);
}

/* What is on the disk now, for the next update's list: /version is the line
 * mkinitramfs.py wrote into the system that runs, the medium's. */
static int write_version(void)
{
    char version[160];

    if (read_text("/version", version, sizeof(version)) <= 0)
        return 1;
    fresh_used = 0;
    add_text("%s\r\n", version);
    return write_file(TARGET "/amithlon/version.txt");
}

static int write_medium_cfg(void)
{
    char system_ident[40], exchange_ident[40], amiga_ident[40];

    ident_text(parts[0].ident, system_ident);
    ident_text(parts[1].ident, exchange_ident);
    ident_text(parts[2].ident, amiga_ident);
    fresh_used = 0;
    add_text("# This disk, by the identifiers of its partitions. Written by the installer.\n"
             "set medium='partuuid=%s'\n"
             "set disks='partuuid=%s,partuuid=%s'\n"
             "set extra='amithlon.boot=auto'\n"
             "set installed=yes\n"
             "# Not what the install medium's menu has: that may start the installer by itself.\n"
             "set menu_entry=amithlon\nset menu_timeout=3\n", system_ident, amiga_ident, exchange_ident);
    return write_file(TARGET "/amithlon/grub/medium.cfg");
}

#define LOADER "EFI/BOOT/BOOTX64.EFI"

static int copy_all(void)
{
    static char to[256], from[256];
    unsigned int loader_crc, cd_crc = 0;
    unsigned long loader = file_size(MAKE "bootx64.efi");

    copied = 0;
    copy_bytes += cd_size + loader;
    for (unsigned int i = 0; i < file_count; ++i) {
        (void)format(from, sizeof(from), "/medium/%s", files[i].name);
        (void)format(to, sizeof(to), TARGET "/%s", files[i].name);
        if (files[i].directory) {
            long result = sys(__NR_mkdir, to, 0755);

            if (result && result != -EEXIST)
                return failed("cannot make the directory", to, result);
        } else if (!copy(from, to, files[i].size, &files[i].crc)) {
            return 0;
        }
    }
    (void)sys(__NR_mkdir, TARGET "/amithlon/shared", 0755);
    if (cd_size && !copy(cd_source, TARGET "/amithlon/cd.iso", cd_size, &cd_crc))
        return 0;
    if (!mount_again())
        return 0;
    copied = 0;
    for (unsigned int i = 0; i < file_count; ++i) {
        (void)format(to, sizeof(to), TARGET "/%s", files[i].name);
        if (!files[i].directory && !check_copy(to, files[i].size, files[i].crc))
            return 0;
    }
    if (cd_size && !check_copy(TARGET "/amithlon/cd.iso", cd_size, cd_crc))
        return 0;
    if (sys(__NR_umount2, TARGET, 0) || !mount_target(0))
        return failed("the new file system cannot be mounted again", "", -EBUSY);
    if (!settings_write(TARGET) || !write_medium_cfg() || !write_version())
        return 0;
    /* Last: with this one a PC with UEFI starts the disk. */
    (void)sys(__NR_mkdir, TARGET "/EFI", 0755);
    (void)sys(__NR_mkdir, TARGET "/EFI/BOOT", 0755);
    if (!copy(MAKE "bootx64.efi", TARGET "/" LOADER, loader, &loader_crc) ||
        !check_copy(TARGET "/" LOADER, loader, loader_crc))
        return 0;
    return !sys(__NR_umount2, TARGET, 0) || failed("the new file system cannot be closed", "", -EBUSY);
}

static int install(int bios)
{
    static unsigned char block[512], code[512], back[512];
    unsigned long last = disk.sectors;
    int good;
    long fd, result;

    tui_progress(progress_title, "Making the partitions", 0, 100);
    if (!same_disk())
        return failed("the disk is not there any more, or is another one", "", -ENODEV);
    (void)sys(__NR_unlink, "/target-disk");
    (void)sys(__NR_mknod, "/target-disk", S_IFBLK | 0600, disk.device);
    fd = sys(__NR_open, "/target-disk", O_RDWR | 0200 /* O_EXCL */);
    if (fd < 0)
        return failed("the disk is in use or cannot be written", "", fd);
    memset(buffer, 0, sizeof(buffer));
    /* From here on nothing that was on the disk can be started or found. */
    good = write_at(fd, buffer, COPY_SIZE, 0) && write_at(fd, buffer, COPY_SIZE, last * 512 - COPY_SIZE);
    for (unsigned int i = 0; i < 3 && good; ++i)
        good = write_at(fd, buffer, COPY_SIZE, parts[i].start * 512) &&
               write_at(fd, buffer, COPY_SIZE, (parts[i].start + parts[i].blocks) * 512 - COPY_SIZE);
    good = good && write_image(fd, MAKE "system.fat", parts[0].start, parts[0].blocks) &&
           write_image(fd, MAKE "exchange.fat", parts[1].start, parts[1].blocks) && (hdtoolbox || write_rdb(fd)) &&
           write_table(fd);
    result = sys(__NR_fsync, fd);
    if (good && result)
        good = failed("writing to the disk failed", "", result);
    if (good) {
        result = sys(__NR_ioctl, fd, BLKRRPART, 0);
        if (result)
            good = failed("the kernel did not read the new partition table", "", result);
    }
    (void)sys(__NR_close, fd);
    if (!good)
        return 0;
    (void)sys(__NR_mkdir, TARGET, 0700);
    if (!partition_node(1, "/target-partition") || !mount_target(0))
        return 0;
    if (!copy_all()) {
        (void)sys(__NR_umount2, TARGET, 0);
        return 0;
    }

    /* GRUB for the BIOS, the very last. */
    tui_progress(progress_title, "Making the disk start", 0, 100);
    fd = sys(__NR_open, MAKE "boot.img", O_RDONLY);
    result = fd < 0 ? fd : read_full(fd, code, 440, 0);
    if (fd >= 0)
        (void)sys(__NR_close, fd);
    if (result != 440)
        return failed("the install medium lacks a good", MAKE "boot.img", -EIO);
    fd = sys(__NR_open, "/target-disk", O_RDWR | 0200 /* O_EXCL */);
    if (fd < 0)
        return failed("the disk is in use or cannot be written", "", fd);
    first_block(block, code, bios);
    good = write_image(fd, MAKE "core.img", CORE_BLOCK, CORE_BLOCKS) && !sys(__NR_fsync, fd) &&
           write_at(fd, block, 512, 0) && !sys(__NR_fsync, fd);
    (void)sys(__NR_ioctl, fd, BLKFLSBUF, 0);
    if (good && (read_full(fd, back, 512, 0) != 512 || !same_bytes(back, block, 512)))
        good = failed("the first block is not on the disk as it was written", "", -EIO);
    (void)sys(__NR_close, fd);
    return good;
}

/* An entry in the firmware's own list of systems, first in its order. A PC
 * starts EFI/BOOT/BOOTX64.EFI of a disk without one too, but not every PC,
 * and not always before another disk's. Returns 0 if it was not made. */
#define EFI_GLOBAL "-8be4df61-93ca-11d2-aa0d-00e098032b8c"

static int firmware_entry(void)
{
    static const char title[] = "Amithlon", path[] = "\\EFI\\BOOT\\BOOTX64.EFI";
    static unsigned char data[1024], old[1024];
    char name[96];
    unsigned int used = 0, number, chosen = 0x10000;
    long fd, length;
    int written;

    (void)sys(__NR_mkdir, "/efivars", 0700);
    if (sys(__NR_mount, "efivarfs", "/efivars", "efivarfs", 0, 0))
        return 0;
    /* The number of an entry of ours from before, or the first free one. */
    for (number = 0; number < 256; ++number) {
        int ours = 1;

        (void)format(name, sizeof(name), "/efivars/Boot00%s%s" EFI_GLOBAL,
                     (char[]){"0123456789ABCDEF"[number >> 4], 0}, (char[]){"0123456789ABCDEF"[number & 15], 0});
        fd = sys(__NR_open, name, O_RDONLY);
        if (fd < 0) {
            if (chosen > 0xffff)
                chosen = number;
            continue;
        }
        length = sys(__NR_read, fd, old, sizeof(old));
        (void)sys(__NR_close, fd);
        for (unsigned int i = 0; i < sizeof(title); ++i)
            ours &= length > 12 + 2 * (long)sizeof(title) && old[10 + 2 * i] == (unsigned char)title[i] && !old[11 + 2 * i];
        if (ours) {
            chosen = number;
            break;
        }
    }
    if (chosen > 0xffff)
        return 0;
    memset(data, 0, sizeof(data));
    put(data, 7, 4);                    /* kept, for boot services, for run time */
    put(data + 4, 1, 4);                /* active */
    put(data + 8, 42 + 4 + 2 * sizeof(path) + 4, 2);
    used = 10;
    for (unsigned int i = 0; i < sizeof(title); ++i, used += 2)
        data[used] = (unsigned char)title[i];
    data[used] = 4;                     /* a partition of a hard disk */
    data[used + 1] = 1;
    put(data + used + 2, 42, 2);
    put(data + used + 4, 1, 4);
    put(data + used + 8, parts[0].start, 8);
    put(data + used + 16, parts[0].blocks, 8);
    memcpy(data + used + 24, parts[0].ident, 16);
    data[used + 40] = 2;
    data[used + 41] = 2;
    used += 42;
    data[used] = 4;                     /* a file on it */
    data[used + 1] = 4;
    put(data + used + 2, 4 + 2 * sizeof(path), 2);
    used += 4;
    for (unsigned int i = 0; i < sizeof(path); ++i, used += 2)
        data[used] = (unsigned char)path[i];
    data[used] = 0x7f;                  /* the end */
    data[used + 1] = 0xff;
    data[used + 2] = 4;
    used += 4;
    (void)format(name, sizeof(name), "/efivars/Boot00%s%s" EFI_GLOBAL,
                 (char[]){"0123456789ABCDEF"[chosen >> 4], 0}, (char[]){"0123456789ABCDEF"[chosen & 15], 0});
    fd = sys(__NR_open, name, O_WRONLY | O_CREAT, 0600);
    if (fd < 0)
        return 0;
    written = sys(__NR_write, fd, data, used) == (long)used;    /* a variable is written in one piece */
    (void)sys(__NR_close, fd);
    if (!written)
        return 0;
    memset(old, 0, sizeof(old));
    fd = sys(__NR_open, "/efivars/BootOrder" EFI_GLOBAL, O_RDONLY);
    length = fd < 0 ? 0 : sys(__NR_read, fd, old, 512);
    if (fd >= 0)
        (void)sys(__NR_close, fd);
    put(data, 7, 4);
    put(data + 4, chosen, 2);
    used = 6;
    for (long at = 4; at + 1 < length; at += 2)
        if (get(old + at, 2) != chosen) {
            data[used++] = old[at];
            data[used++] = old[at + 1];
        }
    fd = sys(__NR_open, "/efivars/BootOrder" EFI_GLOBAL, O_WRONLY | O_CREAT, 0600);
    if (fd < 0)
        return 0;
    written = sys(__NR_write, fd, data, used) == (long)used;
    (void)sys(__NR_close, fd);
    (void)sys(__NR_umount2, "/efivars", 0);
    return written;
}

static void leave(int restart)
{
    tui_end();
    sys(__NR_sync);
    machine_off(restart);
}

/* Lets go of the medium, and opens the drive if it is a CD. */
static void release_medium(void)
{
    long fd;

    if (sys(__NR_umount2, "/medium", 0))
        return;
    (void)sys(__NR_umount2, "/disc", 0);        /* a CD is mounted there as a whole */
    fd = sys(__NR_open, "/medium-device", O_RDONLY | O_NONBLOCK);
    if (fd >= 0) {
        (void)sys(__NR_ioctl, fd, CDROMEJECT, 0);
        (void)sys(__NR_close, fd);
    }
}

static int read_layout(void)
{
    char numbers[200];
    const char *next;
    unsigned int length;
    unsigned long core = 0;

    if (read_text(MAKE "layout", numbers, sizeof(numbers)) <= 0)
        return 0;
    for (const char *line = numbers; *line; line = next) {
        char value[16];
        const char *digits = value;

        next = next_line(line, &length);
        if (value_of(line, length, "system", value, sizeof(value)))
            system_mib = parse_number(&digits);
        else if (value_of(line, length, "exchange", value, sizeof(value)))
            exchange_mib = parse_number(&digits);
        else if (value_of(line, length, "core", value, sizeof(value)))
            core = parse_number(&digits);
    }
    return system_mib && exchange_mib && core == CORE_BLOCK;
}

static void installation(void)
{
    char what[700];
    int step = 0, bios = sys(__NR_access, "/sys/firmware/efi", 0) != 0, entered = 0;

    if (!read_layout() || !find_files("amithlon")) {
        (void)tui_message("error", "This medium cannot install", failure[0] ? failure :
                          "Its directory amithlon/install is missing or damaged.", 1);
        leave(1);
    }
    find_cd();
    if ((copy_bytes + cd_size) / (1UL << 20) + 64 > system_mib) {
        (void)tui_message("error", "This medium cannot install", "It holds more than the disk's first partition "
                          "takes.", 1);
        leave(1);
    }
    settings_read("/medium");
    while (step < 5) {
        int on = step == 0 ? keyboard_screen() : step == 1 ? disk_screen() : step == 2 ? amiga_screen() :
                 step == 3 ? settings_screen(0) : summary_screen();

        if (on) {
            ++step;
        } else if (step) {
            --step;
        } else if (tui_message("leave", "Leave the installer?", "Nothing was written. Enter restarts the PC, Esc "
                               "stays here.", 0)) {
            leave(1);
        }
    }
    if (!install(bios)) {
        (void)format(what, sizeof(what), "%s.\n\nThe disk was changed and does not start. The installation can be "
                     "done again from the beginning. Enter restarts the PC.", failure);
        while (!tui_message("failed", "The installation failed", what, 1)) {}
        leave(1);
    }
    if (!bios)
        entered = firmware_entry();
    release_medium();
    print("installer: done, on %s\n", disk.name);
    (void)format(what, sizeof(what), "Amithlon is on the disk.%s\n\nTake the CD or the stick out, then press Enter to "
                 "restart. The PC starts the CD's small Workbench from the disk until AmigaOS is there. %s\n\n"
                 "What to do then is in amithlon/README.txt on the disk, and in docs/HARDDISK_INSTALL.md.",
                 bios || entered ? "" : " The PC's firmware did not take a boot entry: if it does not start the disk "
                 "by itself, choose the disk in the firmware's boot menu.",
                 hdtoolbox ? "There, partition the disk with HDToolBox first." :
                 "There, format DH0: (and the others), and install AmigaOS from CD0:.");
    while (!tui_message("done", "Finished", what, 0)) {}
    leave(1);
}

/* --- updating a disk that has Amithlon -------------------------------------------- */

#define STAGE "amithlon/update.new"     /* on the disk's first partition: files on their way in */
#define RENEW TARGET "/amithlon/setup/renew"    /* tells /originals to make PC0:AmithlonSetup again */
#define KERNEL "amithlon/vmlinuz"
#define ONE_FILE "EFI/Linux/AMITHLON.EFI"        /* on a stick: the other way to start it (mkusb.py) */
#define START_IMAGE "amithlon/initramfs.cpio.gz"

static struct block system_part;        /* the partition with our files */
static char disk_version[160];
static int switching;           /* old files are being replaced: a failure now leaves a mixture */
static int installed;           /* its medium.cfg says so; without one it is a stick's copy */
static int loader_left;         /* the disk starts by another boot loader, which was left alone */

static int target_node(void)
{
    (void)sys(__NR_mkdir, TARGET, 0700);
    (void)sys(__NR_unlink, "/target-partition");
    return !sys(__NR_mknod, "/target-partition", S_IFBLK | 0600, system_part.device);
}

/* What the mounted disk has: from version.txt, or, installed before that
 * was written, from the log of its last start. */
static void read_version(void)
{
    static const char said[] = "init: this system was ";
    long fd, length;

    disk_version[0] = 0;
    if (read_text(TARGET "/amithlon/version.txt", disk_version, sizeof(disk_version)) > 0) {
        for (char *at = disk_version; *at; ++at)        /* its first line */
            if (*at == '\r' || *at == '\n') {
                *at = 0;
                break;
            }
        tidy(disk_version);
        return;
    }
    disk_version[0] = 0;
    fd = sys(__NR_open, TARGET "/amithlon/log.txt", O_RDONLY);
    if (fd < 0)
        return;
    length = read_full(fd, buffer, sizeof(buffer), 0);
    (void)sys(__NR_close, fd);
    for (long at = 0; at + (long)sizeof(said) < length; ++at)
        if (same_bytes(buffer + at, said, sizeof(said) - 1)) {
            unsigned int used = 0;

            for (at += (long)sizeof(said) - 1; at < length && buffer[at] >= ' ' && used + 1 < sizeof(disk_version); ++at)
                disk_version[used++] = (char)buffer[at];
            disk_version[used] = 0;
            tidy(disk_version);
            return;
        }
}

/* Whether a partition has Amithlon on it: known by its files alone, since
 * its owner may have made the partitions, and given them any names. What
 * else is on the disk does not matter. */
static int has_amithlon(const struct block *block)
{
    unsigned int bytes = 0;
    int found;

    if (!block->partition || !block->sectors || mounted(block) || probe_read(block->device, &bytes, 0) < 0 || !fat())
        return 0;
    system_part = *block;
    if (!target_node() || sys(__NR_mount, "/target-partition", TARGET, "vfat", MS_RDONLY | MS_NODEV | MS_NOSUID |
                              MS_NOEXEC, "umask=077,utf8=1"))
        return 0;
    found = file_size(TARGET "/" KERNEL) && file_size(TARGET "/" START_IMAGE) &&
            (file_size(TARGET "/amithlon/grub/grub.cfg") || file_size(TARGET "/amithlon/options.txt"));
    if (found)
        read_version();
    (void)sys(__NR_umount2, TARGET, 0);
    return found;
}

static void update_item(const struct block *block, struct tui_item *item)
{
    char name[100], size[24], number[3][64];
    unsigned long sectors = 0;

    memset(item, 0, sizeof(*item));
    number[0][0] = 0;
    for (unsigned int i = 0; i < block_count; ++i)
        if (!blocks[i].partition && text_equal(blocks[i].name, block->disk))
            sectors = blocks[i].sectors;
    model(block->disk, name, sizeof(name));
    size_text(sectors, size, sizeof(size));
    (void)serials(block->disk, number);
    (void)format(item->text, sizeof(item->text), "%s, %s%s%s (%s)", name, size, number[0][0] ? ", serial " : "",
                 number[0], block->name);
    item->off = attribute_number(block->disk, "ro") != 0;
    (void)format(item->note, sizeof(item->note), item->off ? "Not possible: it is write-protected.%s" :
                 "Amithlon on it: %s.", item->off ? "" : disk_version[0] ? disk_version : "version not known");
}

static int update_disk_screen(void)
{
    static struct tui_item items[32];
    static struct block found[32];
    int count, at;

    for (;;) {
        count = 0;
        scan_blocks();
        for (unsigned int i = 0; i < block_count && count < 32; ++i)
            if (has_amithlon(&blocks[i])) {
                found[count] = blocks[i];
                update_item(&blocks[i], &items[count++]);
            }
        if (!count) {
            memset(&items[0], 0, sizeof(items[0]));
            (void)format(items[0].text, 100, "Look again");
        }
        at = tui_list("disk", "Disk", count ? "The disk whose Amithlon is to be updated. The Amiga's partitions, "
                      "however many there are, and PC0: are left as they are." :
                      "NO PARTITION WITH AMITHLON'S FILES WAS FOUND on the disks of this PC.", items, count ? count : 1,
                      0);
        if (at < 0)
            return 0;
        if (!count)
            continue;
        if (!has_amithlon(&found[at]))          /* for the version, and whether it is still there */
            continue;
        for (unsigned int i = 0; i < block_count; ++i)
            if (!blocks[i].partition && text_equal(blocks[i].name, system_part.disk)) {
                disk = blocks[i];
                return 1;
            }
    }
}

static int update_summary(void)
{
    char what[1200], medium[160], name[100], size[24];

    if (read_text("/version", medium, sizeof(medium)) <= 0)
        (void)format(medium, sizeof(medium), "version not known");
    model(disk.name, name, sizeof(name));
    size_text(disk.sectors, size, sizeof(size));
    (void)format(what, sizeof(what), "%s, %s, partition %s\n\n  has now:  %s\n  will get: %s\n\n"
                 "Replaced: Linux, the programs around the emulator, firmware, the boot menu and the boot loader.\n\n"
                 "Kept: all other partitions, the Amiga's among them; your settings, the copy of the CD and the log.\n\n"
                 "Enter updates, Esc goes back.", name, size, system_part.name,
                 disk_version[0] ? disk_version : "version not known", medium);
    return tui_message("confirm", "Update this disk?", what, 0);
}

/* The user's, or made from the user's CD: copied only if the disk has none. */
static int users_own(const char *name)
{
    static const char *const names[] = {"amithlon/options.txt", "amithlon/boot.cfg", "amithlon/wifi.txt",
                                        "amithlon/boot.hdf", "amithlon/update.lha", "amithlon/version.txt"};

    for (unsigned int i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (same_letters(name, names[i]))
            return 1;
    return 0;
}

static void source_of(const struct file *file, char *path, unsigned int size)
{
    if (text_equal(file->name, "amithlon/cd.iso"))
        (void)format(path, size, "%s", cd_source);
    else if (text_equal(file->name, LOADER))
        (void)format(path, size, MAKE "bootx64.efi");
    else
        (void)format(path, size, "/medium/%s", file->name);
}

/* Whether two files of the same length have the same bytes. */
static int same_file(const char *a, const char *b, unsigned long size)
{
    static unsigned char other[COPY_SIZE] __attribute__((aligned(4096)));
    long one = sys(__NR_open, a, O_RDONLY), two = sys(__NR_open, b, O_RDONLY);
    int same = one >= 0 && two >= 0;

    for (unsigned long done = 0; same && done < size;) {
        unsigned long piece = size - done < COPY_SIZE ? size - done : COPY_SIZE;

        same = read_full(one, buffer, piece, done) == (long)piece && read_full(two, other, piece, done) == (long)piece &&
               same_bytes(buffer, other, piece);
        done += piece;
        copied += piece;
        tui_progress(progress_title, "Comparing with what is there", copied, copy_bytes);
    }
    if (one >= 0)
        (void)sys(__NR_close, one);
    if (two >= 0)
        (void)sys(__NR_close, two);
    return same;
}

/* Removes a directory with all that is in it. */
static void remove_tree(const char *path)
{
    char entries[2048], inner[300];
    long fd, size;

    for (int again = 1; again;) {
        again = 0;
        fd = sys(__NR_open, path, O_RDONLY | O_DIRECTORY);
        if (fd < 0)
            return;
        size = sys(__NR_getdents64, fd, entries, sizeof(entries));
        (void)sys(__NR_close, fd);
        for (long position = 0; position < size;) {
            const struct entry *entry = (const void *)(entries + position);

            position += entry->length;
            if (entry->name[0] == '.' && (!entry->name[1] || (entry->name[1] == '.' && !entry->name[2])))
                continue;
            (void)format(inner, sizeof(inner), "%s/%s", path, entry->name);
            if (is_directory(inner, entry->type))
                remove_tree(inner);
            else if (sys(__NR_unlink, inner))
                return;
            again = 1;
        }
    }
    (void)sys(__NR_rmdir, path);
}

/* Makes "top" and below it the directories of a file's name. */
static int make_parents(const char *top, const char *name)
{
    char path[300];
    unsigned int at = format(path, sizeof(path), "%s/", top);

    (void)sys(__NR_mkdir, top, 0755);
    for (; *name && at + 1 < sizeof(path); ++name) {
        if (*name == '/') {
            long result;

            path[at] = 0;
            result = sys(__NR_mkdir, path, 0755);
            if (result && result != -EEXIST)
                return failed("cannot make the directory", path, result);
        }
        path[at++] = *name;
    }
    return 1;
}

/* Finds what differs from the disk's and writes it into STAGE; then reads
 * that back. Nothing the disk starts from is touched. */
static int stage_all(void)
{
    static char from[256], to[256];
    unsigned long needed = 0, all = 0;
    struct statfs room;
    long result;

    for (unsigned int i = 0; i < file_count; ++i)
        all += files[i].size;
    copy_bytes = 2 * all;               /* no more than this is read for comparing */
    copied = 0;
    for (unsigned int i = 0; i < file_count; ++i) {
        unsigned long there;

        files[i].staged = 0;
        if (files[i].directory || text_starts(files[i].name, "amithlon/pictures/"))
            continue;
        source_of(&files[i], from, sizeof(from));
        (void)format(to, sizeof(to), TARGET "/%s", files[i].name);
        there = file_size(to);
        if (there && users_own(files[i].name))
            continue;
        if (there == files[i].size && !sys(__NR_access, to, 0) && same_file(from, to, there))
            continue;
        files[i].staged = 1;
        needed += files[i].size;
    }
    remove_tree(TARGET "/" STAGE);      /* of an update that was cut off */
    memset(&room, 0, sizeof(room));
    result = sys(__NR_statfs, TARGET, &room);
    if (result || (unsigned long)room.f_bavail * (unsigned long)room.f_bsize < needed + (16UL << 20)) {
        (void)format(to, sizeof(to), "%lu MiB", (needed >> 20) + 16);
        return failed("the disk's first partition has too little room; free", to, result ? result : -ENOSPC);
    }
    copied = 0;
    copy_bytes = needed;
    for (unsigned int i = 0; i < file_count; ++i) {
        if (!files[i].staged)
            continue;
        source_of(&files[i], from, sizeof(from));
        (void)format(to, sizeof(to), TARGET "/" STAGE "/%s", files[i].name);
        if (!make_parents(TARGET "/" STAGE, files[i].name) || !make_parents(TARGET, files[i].name) ||
            !copy(from, to, files[i].size, &files[i].crc))
            return 0;
    }
    if (!mount_again())
        return 0;
    copied = 0;
    for (unsigned int i = 0; i < file_count; ++i) {
        (void)format(to, sizeof(to), TARGET "/" STAGE "/%s", files[i].name);
        if (files[i].staged && !check_copy(to, files[i].size, files[i].crc))
            return 0;
    }
    if (sys(__NR_umount2, TARGET, 0) || !mount_target(0))
        return failed("the disk's file system cannot be mounted again", "", -EBUSY);
    return 1;
}

/* Linux and its start image belong together, and the loader starts them:
 * they come last, one right behind the other. */
static int rank(const char *name)
{
    return text_equal(name, START_IMAGE) ? 1 : text_equal(name, KERNEL) ? 2 : text_equal(name, LOADER) ? 3 : 0;
}

static int put_in_place(void)
{
    static char from[256], to[256];

    sys(__NR_sync);
    switching = 1;
    for (int now = 0; now < 4; ++now)
        for (unsigned int i = 0; i < file_count; ++i) {
            long result;

            if (!files[i].staged || rank(files[i].name) != now)
                continue;
            (void)format(from, sizeof(from), TARGET "/" STAGE "/%s", files[i].name);
            (void)format(to, sizeof(to), TARGET "/%s", files[i].name);
            result = sys(__NR_rename, from, to);
            if (result)
                return failed("cannot replace", to, result);
        }
    sys(__NR_sync);
    return 1;
}

/* Whether a file of the disk (of up to 1 MiB) has this text in it. */
static int file_has(const char *path, const char *what)
{
    long fd = sys(__NR_open, path, O_RDONLY), length;
    unsigned int size = text_length(what);
    int found = 0;

    if (fd < 0)
        return 0;
    length = read_full(fd, buffer, sizeof(buffer), 0);
    (void)sys(__NR_close, fd);
    for (long at = 0; at + (long)size <= length && !found; ++at)
        found = buffer[at] == (unsigned char)what[0] && same_bytes(buffer + at, what, size);
    return found;
}

/* What is taken from the medium depends on what the disk is: one the
 * installer made (or its owner, with a medium.cfg like that), or a copy of
 * a stick. Its UEFI program is replaced only if it is ours, and only on the
 * first partition, where ours looks for its menu. */
static int choose_files(void)
{
    int cd = file_size("/medium/amithlon/grub/medium.cfg") > 0;

    installed = file_has(TARGET "/amithlon/grub/medium.cfg", "set installed=yes");
    with_install = file_size(TARGET "/amithlon/install/layout") > 0;
    file_count = 0;
    copy_bytes = 0;
    if (!find_files("amithlon"))
        return 0;
    /* A CD's menu begins with the installer where nothing is installed. */
    for (unsigned int i = 0; i < file_count && cd && !installed; ++i)
        if (text_equal(files[i].name, "amithlon/grub/grub.cfg"))
            files[i].directory = 1;
    loader_left = system_part.partition != 1 || !file_has(TARGET "/" LOADER, "/amithlon/grub");
    if (!loader_left && !add_file(LOADER, file_size(MAKE "bootx64.efi"), 0))
        return 0;
    return !file_size(TARGET "/" ONE_FILE) || !file_size("/medium/" ONE_FILE) ||
           add_file(ONE_FILE, file_size("/medium/" ONE_FILE), 0);
}

/* The menu's defaults of a disk stand in its medium.cfg. One made by
 * mkusb.py --harddisk had none there: grub.cfg had them, which is now the
 * medium's. */
static int complete_medium_cfg(void)
{
    static const char path[] = TARGET "/amithlon/grub/medium.cfg";

    if (!installed || read_text(path, text, sizeof(text)) <= 0)
        return 1;
    for (const char *at = text; *at; ++at)
        if (text_starts(at, "set menu_entry="))
            return 1;
    fresh_used = 0;
    add_text("%s\nset menu_entry=amithlon\nset menu_timeout=3\n", text);
    return write_file(path);
}

/* GRUB for the BIOS: block 0's code, not the table behind it, and its own
 * partition. Written only if they differ and are ours: ours load the second
 * from CORE_BLOCK, and look for the menu on partition 1. */
static int update_boot_code(void)
{
    static unsigned char block[512], code[512];
    const struct block *core = 0;
    unsigned long size = file_size(MAKE "core.img");
    long fd = sys(__NR_open, MAKE "boot.img", O_RDONLY), in, result;
    int good = 1, same = 1, ours = 0;

    result = fd < 0 ? fd : read_full(fd, code, 440, 0);
    if (fd >= 0)
        (void)sys(__NR_close, fd);
    if (result != 440 || !size)
        return failed("the install medium lacks a good", MAKE "boot.img", -EIO);
    for (unsigned int i = 0; i < block_count; ++i)
        if (blocks[i].partition && text_equal(blocks[i].disk, disk.name) && text_equal(blocks[i].label, "BIOSBOOT") &&
            attribute_number(blocks[i].name, "start") == CORE_BLOCK && blocks[i].sectors * 512 >= size)
            core = &blocks[i];
    (void)sys(__NR_unlink, "/target-disk");
    (void)sys(__NR_mknod, "/target-disk", S_IFBLK | 0600, disk.device);
    fd = sys(__NR_open, "/target-disk", O_RDONLY);
    if (fd < 0 || read_full(fd, block, 512, 0) != 512) {
        if (fd >= 0)
            (void)sys(__NR_close, fd);
        return failed("the first block cannot be read", "", fd < 0 ? fd : -EIO);
    }
    for (unsigned int at = 0; at + 5 < 440; ++at)
        ours |= same_bytes(block + at, "GRUB ", 5);
    ours = ours && core && system_part.partition == 1 && get(block + 0x5c, 8) == CORE_BLOCK;
    if (!ours)
        print("installer: the boot loader for a BIOS on %s is not ours, or there is none: left as it is\n", disk.name);
    in = sys(__NR_open, MAKE "core.img", O_RDONLY);
    for (unsigned long done = 0; ours && done < size && same; done += 512) {
        static unsigned char there[512], wanted[512];
        long got = read_full(in, wanted, 512, done);

        same = got > 0 && read_full(fd, there, 512, CORE_BLOCK * 512 + done) == 512 &&
               same_bytes(wanted, there, (unsigned long)got);
    }
    if (in >= 0)
        (void)sys(__NR_close, in);
    (void)sys(__NR_close, fd);
    if (!ours || (same && same_bytes(block, code, 440))) {
        loader_left = loader_left && !ours;
        return 1;
    }
    loader_left = 0;
    fd = sys(__NR_open, "/target-disk", O_RDWR | 0200 /* O_EXCL */);
    if (fd < 0)
        return failed("the disk is in use or cannot be written", "", fd);
    if (!same)
        good = write_image(fd, MAKE "core.img", CORE_BLOCK, core->sectors) && !sys(__NR_fsync, fd);
    if (good && !same_bytes(block, code, 440)) {
        memcpy(block, code, 440);
        good = write_at(fd, block, 512, 0) && !sys(__NR_fsync, fd);
    }
    (void)sys(__NR_ioctl, fd, BLKFLSBUF, 0);
    (void)sys(__NR_close, fd);
    if (!good && !failure[0])
        (void)failed("the boot loader could not be written", "", -EIO);
    return good;
}

/* Is the partition still the one that was chosen? */
static int same_part(void)
{
    struct block was = system_part;

    if (!same_disk())
        return 0;
    for (unsigned int i = 0; i < block_count; ++i)
        if (text_equal(blocks[i].name, was.name) && blocks[i].device == was.device && blocks[i].sectors == was.sectors)
            return 1;
    return 0;
}

/* Whether the disk has a PC0:, by the names /originals looks for. */
static int exchange_there(void)
{
    for (unsigned int i = 0; i < block_count; ++i)
        if (blocks[i].partition && text_equal(blocks[i].disk, disk.name) &&
            (text_equal(blocks[i].label, "AMIEXCHHD") || text_equal(blocks[i].label, "AMIGAXCHG")))
            return 1;
    return 0;
}

/* On a prebuilt stick the start image has no emulator: it has to come from
 * files made from the CD, which the disk has already or gets now. */
static int emulator_there(void)
{
    return !file_size("/medium/amithlon/originals.list") || file_size("/medium/amithlon/payload/linuxrc") ||
           file_size(TARGET "/amithlon/payload/linuxrc") || file_size(TARGET "/amithlon/cd.iso") || cd_size;
}

static int update_all(void)
{
    int good, setup = 0;

    failure[0] = 0;
    switching = 0;
    if (!same_part())
        return failed("the disk is not there any more, or is another one", "", -ENODEV);
    if (!target_node() || !mount_target(0))
        return failed("the disk's first partition cannot be mounted", "", -EIO);
    if (!emulator_there()) {
        (void)sys(__NR_umount2, TARGET, 0);
        return failed("neither this stick nor the disk has the AmigaOS XL CD's image, which the emulator is taken "
                      "from: copy it onto the stick", "", -ENOENT);
    }
    /* The CD: kept, but an install CD (mkiso.py) has a newer AmithlonSetup. */
    good = choose_files();
    if (good && cd_size && (text_equal(cd_source, "/medium-device") || !file_size(TARGET "/amithlon/cd.iso")))
        good = add_file("amithlon/cd.iso", cd_size, 0);
    good = good && stage_all();
    for (unsigned int i = 0; i < file_count && good; ++i)
        setup |= files[i].staged && text_starts(files[i].name, "amithlon/setup/");
    if (good && setup) {
        /* First, so that it cannot be missing: too early it does no harm. */
        fresh_used = 0;
        add_text("PC0:AmithlonSetup is made again at the next start, which removes this file.\r\n");
        good = make_parents(TARGET, "amithlon/setup/renew") && write_file(RENEW);
    }
    good = good && put_in_place() && complete_medium_cfg() && write_version();
    if (good || !switching)
        remove_tree(TARGET "/" STAGE);
    if (sys(__NR_umount2, TARGET, 0) && good)
        good = failed("the disk's file system cannot be closed", "", -EBUSY);
    sys(__NR_sync);
    if (good) {
        tui_progress(progress_title, "Checking the boot loader", 0, 100);
        good = update_boot_code();
    }
    return good;
}

static void update(void)
{
    char what[900];
    int step = 0, prebuilt;

    progress_title = "Updating Amithlon";
    if (!read_layout()) {
        (void)tui_message("error", "This medium cannot update", "Its directory amithlon/install is missing or damaged.",
                          1);
        leave(1);
    }
    find_cd();
    while (step < 2) {
        if (step ? update_summary() : update_disk_screen())
            ++step;
        else if (step)
            --step;
        else if (tui_message("leave", "Leave the updater?", "Nothing was written. Enter restarts the PC, Esc stays "
                             "here.", 0))
            leave(1);
    }
    if (!update_all()) {
        (void)format(what, sizeof(what), "%s.\n\n%s Enter restarts the PC.", failure, switching ?
                     "Some files are new and some are old: do the update again. The Amiga's partitions were not "
                     "touched." : "The disk is as it was, and starts as before.");
        while (!tui_message("failed", "The update failed", what, 1)) {}
        leave(1);
    }
    prebuilt = file_size("/medium/amithlon/setup/setup.list") > 0;
    release_medium();
    print("installer: updated %s\n", disk.name);
    (void)format(what, sizeof(what), "Amithlon on the disk is up to date.%s\n\nTake the CD or the stick out, then "
                 "press Enter to restart.\n\nThe Amiga's own drivers and libraries (sound, network, Warp3D, PowerPC) "
                 "are in its partitions and were not changed. To renew them too, start AmigaOS, %s, and restart.",
                 loader_left ? " Its boot loader is not this installer's and was left as it was." : "",
                 prebuilt && exchange_there() ?
                 "type this in a Shell:\n\n  execute PC0:AmithlonSetup/install\n\nLet it finish" :
                 !prebuilt && text_equal(cd_source, "/medium-device") ?
                 "type this in a Shell:\n\n  execute CD0:AmithlonSetup/install\n\nLet it finish" :
                 "run the script \"install\" of a setup CD of this version (mksetupcd.py makes one)");
    while (!tui_message("done", "Finished", what, 0)) {}
    leave(1);
}

static void settings_only(void)
{
    settings_read("/medium");
    while (settings_screen(1)) {
        if (settings_write("/medium"))
            break;
        (void)tui_message("error", "The settings were not saved", failure, 1);
    }
    leave(1);
}

int main(void)
{
    char name[16] = "", kind[16] = "";
    int serial;

    (void)console_open();
    /* No messages of the kernel across the dialogs; they are in its log. */
    (void)sys(__NR_syslog, 8 /* the console's level */, 0, 1);
    (void)boot_option_value("amithlon.install_tty", name, sizeof(name));
    (void)boot_option_value("amithlon.install", kind, sizeof(kind));
    serial = text_equal(name, "ttyS0");
    if (!tui_begin(serial ? "/installer-tty" : "/dev/console", serial ? device_number(4, 64) : 0,
                   text_equal(kind, "settings") ? "Amithlon: settings" : text_equal(kind, "update") ?
                   "Amithlon: update of a hard disk" : "Amithlon: installation on a hard disk")) {
        print("installer: no screen to show itself on\n");
        sleep_ms(10000);
        machine_off(1);
    }
    sleep_ms(1000);                     /* disks and keyboards on USB */
    if (text_equal(kind, "settings"))
        settings_only();
    if (text_equal(kind, "update"))
        update();
    installation();
    for (;;)
        sleep_ms(1000);
}
