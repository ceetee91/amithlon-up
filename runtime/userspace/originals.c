// SPDX-License-Identifier: GPL-2.0-only
/* /originals: makes on the PC what a prebuilt stick leaves out.
 *
 * A prebuilt stick (mkusb.py --prebuilt) has nothing of Amithlon or AmigaOS
 * on it, so that it can be given away. Whoever has the CD copies two files
 * onto its first partition, the one named AMITHLON that every system can
 * write:
 *
 *   the image of the AmigaOS XL CD, as any NAME.iso    (or the CD in a drive)
 *   the Amithlon 1.31 update, as any NAME.lha
 *
 * At every start /init (diskinit.c) runs this program, before the Amiga's
 * disks are put in place. It does what is not done yet, so the first start
 * takes a minute and the others a moment:
 *
 *   1. The original files of the emulator (the payload): out of the CD's
 *      isolinux/bigird.gz, a compressed ext2 image, each checked against
 *      /payload.sha256 as extract_payload.py does, with the same repair of
 *      a known damaged copy. They are kept in amithlon/payload/ on the
 *      stick and put where the emulator looks for them (mkinitramfs.py
 *      payload_entries) at every start.
 *   2. The CD image becomes amithlon/cd.iso, which the Amiga has as CD0:
 *      (cd_init.c) and the installer copies; the update becomes
 *      amithlon/update.lha. A CD in a drive is copied there.
 *   3. What mkusb.py made from the original boot disk on other sticks, the
 *      jobs of amithlon/originals.list (mkusb.py prebuilt_list): the boot
 *      disk, the Amiga partition tables of the second disk and of the
 *      installer's disks, and the blocks that make a FAT volume PC0:
 *      (mkdisk.py, whose functions are repeated below; each result is
 *      checked against the digest mkusb.py computed from its own copy).
 *   4. The setup, PC0:AmithlonSetup: this project's files from
 *      amithlon/setup/files, and those of amithlon/setup/setup.list
 *      (mksetupcd.py --recipe), taken out of the CD and the update and
 *      checked against their digests.
 *
 * Nothing that is there already is written again, and nothing of the user
 * is ever overwritten, but for the drawer AmithlonSetup after an update of
 * the disk (installer.c, amithlon/setup/renew): a boot disk that exists stays, a partition table is
 * written only where the blocks are zeros. Without the CD it says what to
 * do and switches the PC off: without the emulator there is nothing to
 * start. Without the update everything but the setup is made.
 */
#include "sys.h"
#include "blocks.h"
#include <linux/fcntl.h>
#include <linux/mount.h>
#include <asm/stat.h>
#include "originals/sha256.h"
#include "originals/inflate.h"
#include "originals/ext2.h"
#include "originals/iso9660.h"
#include "originals/lha.h"

#define MEDIUM "/medium"
#define LIST MEDIUM "/amithlon/originals.list"
#define PAYLOAD MEDIUM "/amithlon/payload"
#define CD_IMAGE MEDIUM "/amithlon/cd.iso"
#define UPDATE MEDIUM "/amithlon/update.lha"
#define SETUP MEDIUM "/amithlon/setup"
#define RENEW SETUP "/renew"    /* the installer updated the setup's files: make the drawer again */
#define EXCHANGE "/exchange"
#define DRAWER EXCHANGE "/AmithlonSetup"
#define DRAWER_NEW EXCHANGE "/AmithlonSetup.new"
#define MIB (1024UL * 1024)
#define PROT_READ 1
#define PROT_WRITE 2
#define MAP_PRIVATE 0x02
#define MAP_ANONYMOUS 0x20

static int problems;

static void complain(const char *text, const char *name)
{
    print("originals: %s%s%s\n", text, name[0] ? ": " : "", name);
    ++problems;
}

/* --- memory and files ------------------------------------------------------------ */

static void *allocate(unsigned long bytes)
{
    long address = sys(__NR_mmap, 0, bytes ? bytes : 1, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    return address < 0 && address > -4096 ? 0 : (void *)address;
}

static void release(void *address, unsigned long bytes)
{
    if (address)
        (void)sys(__NR_munmap, address, bytes ? bytes : 1);
}

static long file_size(const char *path)
{
    struct stat status;

    if (sys(__NR_stat, path, &status))
        return -1;
    return (long)status.st_size;
}

static int is_directory(const char *path)
{
    struct stat status;

    return sys(__NR_stat, path, &status) == 0 && (status.st_mode & 0170000) == 0040000;
}

static long read_at(long fd, void *buffer, unsigned long length, unsigned long offset)
{
    unsigned long have = 0;

    while (have < length) {
        long got = sys(__NR_pread64, fd, (char *)buffer + have, length - have, offset + have);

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

static int write_at(long fd, const void *data, unsigned long length, unsigned long offset)
{
    const char *from = data;

    while (length) {
        long wrote = sys(__NR_pwrite64, fd, from, length, offset);

        if (wrote == -EINTR)
            continue;
        if (wrote <= 0)
            return 0;
        from += wrote;
        offset += (unsigned long)wrote;
        length -= (unsigned long)wrote;
    }
    return 1;
}

/* The whole file, in memory of its own; release() it with its size. */
static unsigned char *load(const char *path, unsigned long *size)
{
    long fd = sys(__NR_open, path, O_RDONLY), length;
    unsigned char *data;

    if (fd < 0)
        return 0;
    length = sys(__NR_lseek, fd, 0, 2 /* SEEK_END */);
    data = length < 0 ? 0 : allocate((unsigned long)length);
    if (data && read_at(fd, data, (unsigned long)length, 0) != length) {
        release(data, (unsigned long)length);
        data = 0;
    }
    (void)sys(__NR_close, fd);
    if (data)
        *size = (unsigned long)length;
    return data;
}

/* Makes the directories above `path`. */
static void make_parents(const char *path)
{
    char part[512];
    unsigned int i;

    for (i = 0; path[i] && i < sizeof(part) - 1; ++i) {
        if (path[i] == '/' && i) {
            part[i] = 0;
            (void)sys(__NR_mkdir, part, 0755);
        }
        part[i] = path[i];
    }
}

/* Writes a file whole: under another name first, which becomes `path` once
 * all of it is on the medium. */
static int store(const char *path, const void *data, unsigned long length, unsigned int mode)
{
    char tmp[520];
    long fd;
    int done;

    make_parents(path);
    (void)format(tmp, sizeof(tmp), "%s.tmp", path);
    fd = sys(__NR_open, tmp, O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0) {
        complain("cannot write", path);
        return 0;
    }
    done = write_at(fd, data, length, 0) && sys(__NR_fsync, fd) == 0;
    (void)sys(__NR_close, fd);
    if (!done || sys(__NR_rename, tmp, path)) {
        (void)sys(__NR_unlink, tmp);
        complain("cannot write (is the stick full?)", path);
        return 0;
    }
    return 1;
}

static void digest_of(const void *data, unsigned long length, char hex[65])
{
    struct sha256_state state;
    unsigned char digest[32];

    sha256_init(&state);
    sha256_update(&state, data, length);
    sha256_final(&state, digest);
    sha256_hex(digest, hex);
}

static int same_hex(const char *a, const char *b)
{
    for (unsigned int i = 0; i < 64; ++i)
        if (!a[i] || a[i] != b[i])
            return 0;
    return 1;
}

static int all_zeros(const unsigned char *data, unsigned long length)
{
    for (unsigned long i = 0; i < length; ++i)
        if (data[i])
            return 0;
    return 1;
}

/* Lower-case ASCII comparison of the end of a name. */
static int ends_with(const char *name, const char *end)
{
    unsigned long n = text_length(name), e = text_length(end);

    if (n < e)
        return 0;
    for (unsigned long i = 0; i < e; ++i) {
        char c = name[n - e + i];

        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if (c != end[i])
            return 0;
    }
    return 1;
}

struct directory_entry {
    unsigned long inode;
    long offset;
    unsigned short length;
    unsigned char type;
    char name[];
};

/* Calls `each` for every name in a directory but "." and ".."; stops when it
 * returns nonzero, and returns that. `each` may call it again for a
 * directory inside (copy_tree), so the entries are its own. */
static int each_name(const char *directory, int (*each)(void *context, const char *name, int is_dir), void *context)
{
    char entries[4096];
    long fd = sys(__NR_open, directory, O_RDONLY | O_DIRECTORY), size;
    int result = 0;

    if (fd < 0)
        return 0;
    while (!result && (size = sys(__NR_getdents64, fd, entries, sizeof(entries))) > 0)
        for (long at = 0; at < size && !result;) {
            const struct directory_entry *entry = (const void *)(entries + at);

            at += entry->length;
            if (entry->name[0] == '.' && (!entry->name[1] || (entry->name[1] == '.' && !entry->name[2])))
                continue;
            result = each(context, entry->name, entry->type == 4 /* DT_DIR */);
        }
    (void)sys(__NR_close, fd);
    return result;
}

/* --- the CD -------------------------------------------------------------------- */

static long cd_fd = -1;
static char cd_path[300];
static int cd_is_drive;
static struct iso cd;

static long cd_read(void *context, void *buffer, unsigned long length, unsigned long long offset)
{
    (void)context;
    return read_at(cd_fd, buffer, length, (unsigned long)offset);
}

/* Opens an image or a drive and keeps it if it is the AmigaOS XL CD, which
 * is taken to be so if it has isolinux/bigird.gz; the files in that are
 * checked one by one later. */
static int try_cd(const char *path, int drive)
{
    struct iso_file file;

    cd_fd = sys(__NR_open, path, O_RDONLY);
    if (cd_fd < 0)
        return 0;
    if (iso_open(&cd, cd_read, 0) == 0 && iso_lookup(&cd, "isolinux/bigird.gz", &file) == 0) {
        (void)format(cd_path, sizeof(cd_path), "%s", path);
        cd_is_drive = drive;
        return 1;
    }
    (void)sys(__NR_close, cd_fd);
    cd_fd = -1;
    return 0;
}

static int try_iso_file(void *context, const char *name, int is_dir)
{
    char path[300];

    if (is_dir || !ends_with(name, ".iso"))
        return 0;
    (void)format(path, sizeof(path), "%s/%s", (const char *)context, name);
    return try_cd(path, 0);
}

/* The CD: amithlon/cd.iso, an image anywhere at the top of the stick or in
 * amithlon/, or a drive with the CD in it. */
static int find_cd(void)
{
    if (cd_fd >= 0)
        return 1;
    if (try_cd(CD_IMAGE, 0) || each_name(MEDIUM, try_iso_file, MEDIUM) ||
        each_name(MEDIUM "/amithlon", try_iso_file, MEDIUM "/amithlon"))
        return 1;
    for (int unit = 0; unit < 4; ++unit) {
        char path[64], number[32];
        const char *digits = number;
        unsigned long major, minor;

        (void)format(path, sizeof(path), "/sys/class/block/sr%d/dev", unit);
        if (read_text(path, number, sizeof(number)) <= 0)
            continue;
        major = parse_number(&digits);
        if (*digits++ != ':')
            continue;
        minor = parse_number(&digits);
        (void)sys(__NR_unlink, "/originals-cd");
        if (sys(__NR_mknod, "/originals-cd", S_IFBLK | 0400, device_number(major, minor)) == 0 &&
            try_cd("/originals-cd", 1))
            return 1;
    }
    return 0;
}

/* A file of the CD, in memory of its own. */
static unsigned char *cd_file(const char *path, unsigned long *size)
{
    struct iso_file file;
    unsigned char *data;

    if (!find_cd() || iso_lookup(&cd, path, &file) || file.directory || file.size > 1024UL * MIB)
        return 0;
    data = allocate((unsigned long)file.size);
    if (data && read_at(cd_fd, data, (unsigned long)file.size, (unsigned long)file.offset) != (long)file.size) {
        release(data, (unsigned long)file.size);
        return 0;
    }
    *size = (unsigned long)file.size;
    return data;
}

/* --- 1. the payload ------------------------------------------------------------ */

/* As extract_payload.py FILES and mkinitramfs.py payload_entries. */
static const struct {
    const char *name, *inside, *place;
    unsigned int mode;
} payload[] = {
    {"linuxrc", "/linuxrc", "/linuxrc", 0755},
    {"linuxrc.symbols", "/linuxrc.symbols", "/linuxrc.symbols", 0644},
    {"direct_access", "/tmp/direct_access", "/tmp/direct_access", 0644},
    {"cmdline", "/tmp/cmdline", "/tmp/cmdline", 0644},
    {"uaefiles/shape.rom", "/newdisk/uaefiles/shape.rom", "/newdisk/uaefiles/shape.rom", 0644},
    {"uaefiles/0xf00000.bin", "/newdisk/uaefiles/0xf00000.bin", "/newdisk/uaefiles/0xf00000.bin", 0644},
    {"uaefiles/0xf10000.bin", "/newdisk/uaefiles/0xf10000.bin", "/newdisk/uaefiles/0xf10000.bin", 0644},
    {"uaefiles/0xf11000.bin", "/newdisk/uaefiles/0xf11000.bin", "/newdisk/uaefiles/0xf11000.bin", 0644},
    {"uaefiles/0xf12000.bin", "/newdisk/uaefiles/0xf12000.bin", "/newdisk/uaefiles/0xf12000.bin", 0644},
    {"uaefiles/0xf13000.bin", "/newdisk/uaefiles/0xf13000.bin", "/newdisk/uaefiles/0xf13000.bin", 0644},
    {"uaefiles/uaehard.img", "/newdisk/uaefiles/uaehard.img", "/newdisk/uaefiles/uaehard.img", 0644},
    {"uaefiles/uaesana.img", "/newdisk/uaefiles/uaesana.img", "/newdisk/uaefiles/uaesana.img", 0644},
    {"uaefiles/diskfile_haage", "/newdisk/uaefiles/diskfile_haage", "/newdisk/uaefiles/diskfile_haage", 0644},
    {"uaefiles/fat95", "/newdisk/uaefiles/fat95", "/newdisk/uaefiles/fat95", 0644},
    {"uaefiles/links", "/newdisk/uaefiles/links", "/newdisk/uaefiles/links", 0644},
};
#define PAYLOAD_FILES (sizeof(payload) / sizeof(payload[0]))

/* The damaged copy of the CD (extract_payload.py DAMAGE): the bytes of the
 * boot disk whose bit 1 was lost. */
static const unsigned int damage[] = {
    8158280, 8158284, 8158288, 8158292, 8158296, 8158300, 8158616, 8158620, 8158624,
    8158628, 8158632, 8159196, 8159468, 8159472, 8159592, 8159704, 8159808, 8159812,
    8159816, 8159912, 8159916, 8160192, 8160280, 8160360, 8160444, 8160520, 8160600,
    8160672, 8160884, 8160952, 8161212, 8161396, 8161452, 8161568, 8161680, 8161788,
    8161792, 8161844, 8162000, 8162048, 8162100, 8162200, 8162344, 8162532, 8162928,
    8163012, 8163016, 8163136, 8163176, 8163216, 8163376, 8163532,
};

static char expected[PAYLOAD_FILES][65];

/* /payload.sha256, as mkinitramfs.py puts it into the image. */
static int read_digests(void)
{
    static char text[4096];
    long length = read_text("/payload.sha256", text, sizeof(text));
    unsigned int found = 0;

    if (length <= 0)
        return 0;
    for (char *line = text; *line;) {
        char *end = line, *name;

        while (*end && *end != '\n')
            ++end;
        name = line;
        while (name < end && *name != ' ')
            ++name;
        while (name < end && *name == ' ')
            ++name;
        for (unsigned int i = 0; i < PAYLOAD_FILES; ++i) {
            unsigned long n = text_length(payload[i].name);

            if ((unsigned long)(end - name) == n && same_bytes(name, payload[i].name, n) && name - line >= 64) {
                memcpy(expected[i], line, 64);
                expected[i][64] = 0;
                ++found;
            }
        }
        line = *end ? end + 1 : end;
    }
    return found == PAYLOAD_FILES;
}

static int payload_matches(unsigned int i, const unsigned char *data, unsigned long length)
{
    char hex[65];

    digest_of(data, length, hex);
    return same_hex(hex, expected[i]);
}

/* Takes the payload out of the CD into amithlon/payload/. */
static int extract_payload(void)
{
    unsigned long packed_size, size, image_size;
    unsigned char *packed = cd_file("isolinux/bigird.gz", &packed_size), *image;
    long unpacked;
    int crc_ok = 0, all = 1;

    if (!packed)
        return 0;
    print("originals: taking the emulator's files out of %s\n", cd_is_drive ? "the CD in the drive" : cd_path);
    unpacked = gzip_size(packed, packed_size);
    image_size = unpacked > 0 ? (unsigned long)unpacked : 0;
    image = image_size ? allocate(image_size) : 0;
    unpacked = image ? gunzip(packed, packed_size, image, image_size, &crc_ok) : -1;
    release(packed, packed_size);
    if (unpacked <= 0) {
        complain("isolinux/bigird.gz on the CD cannot be unpacked: the image is damaged or incomplete", "");
        release(image, image_size);
        return 0;
    }
    if (!crc_ok)
        print("originals: isolinux/bigird.gz fails its own checksum; trying the known repair\n");
    size = (unsigned long)unpacked;
    for (unsigned int i = 0; i < PAYLOAD_FILES && all; ++i) {
        unsigned long inode;
        long length = ext2_lookup(image, size, payload[i].inside, &inode) ? -1 :
                      ext2_file_size(image, size, inode);
        unsigned char *data = length >= 0 ? allocate((unsigned long)length) : 0;
        char path[200];

        if (!data || ext2_read(image, size, inode, data, (unsigned long)length) != length) {
            complain("not on this CD's start image", payload[i].inside);
            all = 0;
        } else {
            if (!payload_matches(i, data, (unsigned long)length) &&
                text_equal(payload[i].name, "uaefiles/diskfile_haage")) {
                for (unsigned int d = 0; d < sizeof(damage) / sizeof(damage[0]); ++d)
                    if (damage[d] < (unsigned long)length)
                        data[damage[d]] |= 0x02;
                if (payload_matches(i, data, (unsigned long)length))
                    print("originals: %s: %u damaged bytes set right\n", payload[i].name,
                          (unsigned int)(sizeof(damage) / sizeof(damage[0])));
            }
            if (!payload_matches(i, data, (unsigned long)length)) {
                complain("this is not the file this system was made for (another release of Amithlon, "
                         "or a damaged copy of the CD)", payload[i].inside);
                all = 0;
            } else {
                (void)format(path, sizeof(path), PAYLOAD "/%s", payload[i].name);
                all = store(path, data, (unsigned long)length, 0644);
            }
        }
        release(data, length > 0 ? (unsigned long)length : 0);
    }
    release(image, image_size);
    return all;
}

/* Puts amithlon/payload/ where the emulator looks for its files, each one
 * checked. Returns 1 if all of them are there and right. */
static int place_payload(int report)
{
    for (unsigned int i = 0; i < PAYLOAD_FILES; ++i) {
        char path[200];
        unsigned long length;
        unsigned char *data;
        int right;

        (void)format(path, sizeof(path), PAYLOAD "/%s", payload[i].name);
        data = load(path, &length);
        right = data && payload_matches(i, data, length);
        if (right) {
            make_parents(payload[i].place);
            (void)sys(__NR_unlink, payload[i].place);
            long fd = sys(__NR_open, payload[i].place, O_WRONLY | O_CREAT | O_TRUNC, payload[i].mode);

            right = fd >= 0 && write_at(fd, data, length, 0);
            if (fd >= 0)
                (void)sys(__NR_close, fd);
        }
        if (data)
            release(data, length);
        if (!right) {
            if (report)
                complain("missing or wrong", path);
            return 0;
        }
    }
    return 1;
}

/* --- 2. the CD and the update on the stick ------------------------------------- */

/* The image becomes amithlon/cd.iso; a CD in a drive is copied there. */
static void keep_cd(void)
{
    static unsigned char buffer[1 << 20];
    unsigned long size, done = 0, told = 0;
    long fd;

    if (file_size(CD_IMAGE) > 0 || !find_cd())
        return;
    if (!cd_is_drive) {
        if (sys(__NR_rename, cd_path, CD_IMAGE))
            complain("could not move the CD image to amithlon/cd.iso", cd_path);
        else
            print("originals: %s is now amithlon/cd.iso, the Amiga's CD0:\n", cd_path);
        return;
    }
    size = (unsigned long)sys(__NR_lseek, cd_fd, 0, 2);
    fd = sys(__NR_open, CD_IMAGE ".tmp", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0 || (long)size <= 0) {
        complain("cannot copy the CD", "");
        return;
    }
    print("originals: copying the CD to amithlon/cd.iso (%lu MB)\n", size / 1000000);
    while (done < size) {
        unsigned long piece = size - done < sizeof(buffer) ? size - done : sizeof(buffer);
        long got = read_at(cd_fd, buffer, piece, done);

        if (got <= 0 || !write_at(fd, buffer, (unsigned long)got, done))
            break;
        done += (unsigned long)got;
        if (done - told >= 50 * 1000000UL) {
            print("originals: %lu MB\n", done / 1000000);
            told = done;
        }
    }
    if (done == size && sys(__NR_fsync, fd) == 0) {
        (void)sys(__NR_close, fd);
        (void)sys(__NR_rename, CD_IMAGE ".tmp", CD_IMAGE);
        return;
    }
    (void)sys(__NR_close, fd);
    (void)sys(__NR_unlink, CD_IMAGE ".tmp");
    complain("the CD could not be read to its end", "");
}

/* The update: amithlon/update.lha, or the archive at the top of the stick or
 * in amithlon/ that holds AmithlonUpdate/InstallData.lha. */
static int update_inside(const char *path)
{
    unsigned long size;
    unsigned char *data = load(path, &size);
    struct lha archive;
    struct lha_entry entry;
    int found = 0;

    if (!data)
        return 0;
    lha_open(&archive, data, size);
    while (!found && lha_next(&archive, &entry) == 1)
        found = text_equal(entry.name, "AmithlonUpdate/InstallData.lha");
    release(data, size);
    return found;
}

static int try_update(void *context, const char *name, int is_dir)
{
    char path[300];

    if (is_dir || !ends_with(name, ".lha"))
        return 0;
    (void)format(path, sizeof(path), "%s/%s", (const char *)context, name);
    if (!update_inside(path))
        return 0;
    if (sys(__NR_rename, path, UPDATE)) {
        complain("could not move the update to amithlon/update.lha", path);
        return 0;
    }
    print("originals: %s is now amithlon/update.lha\n", path);
    return 1;
}

static int find_update(void)
{
    return update_inside(UPDATE) || each_name(MEDIUM, try_update, MEDIUM) ||
           each_name(MEDIUM "/amithlon", try_update, MEDIUM "/amithlon");
}

/* --- 3. Amiga disks (mkdisk.py) ------------------------------------------------- */

#define BLOCK 512UL
#define HEADS 16UL
#define SECTORS 63UL
#define NONE 0xffffffffU
#define FFS 0x444f5303U
#define PFS3 0x50465303U
#define PFS3_VERSION (19U << 16 | 2)
#define FAT95 0x46415401U
#define BRIDGE_RDSK 3UL
#define BRIDGE_PART 16UL
#define BRIDGE_FSHD 17UL

static unsigned int get_long(const unsigned char *block, unsigned int index)
{
    const unsigned char *p = block + 4 * index;

    return (unsigned int)p[0] << 24 | (unsigned int)p[1] << 16 | (unsigned int)p[2] << 8 | p[3];
}

static void put_long(unsigned char *block, unsigned int index, unsigned int value)
{
    unsigned char *p = block + 4 * index;

    p[0] = (unsigned char)(value >> 24);
    p[1] = (unsigned char)(value >> 16);
    p[2] = (unsigned char)(value >> 8);
    p[3] = (unsigned char)value;
}

/* mkdisk.sealed: the checksum in long 2, over as many longs as long 1 says. */
static void seal(unsigned char *block)
{
    unsigned int count = get_long(block, 1), sum = 0;

    if (count > 128)
        count = 128;
    put_long(block, 2, 0);
    for (unsigned int i = 0; i < count; ++i)
        sum += get_long(block, i);
    put_long(block, 2, 0U - sum);
}

static void put_name(unsigned char *block, unsigned int index, const char *name)
{
    unsigned long n = text_length(name);

    memset(block + 4 * index, 0, 32);
    block[4 * index] = (unsigned char)n;
    memcpy(block + 4 * index + 1, name, n);
}

/* mkdisk.stored_segments: a program as a chain of LSEG blocks from block
 * `first` on, into out; returns how many blocks. */
static unsigned long segments(const unsigned char *code, unsigned long length, unsigned long first,
                              unsigned char *out)
{
    unsigned long padded = (length + 3) / 4 * 4, count = (padded + 491) / 492;

    for (unsigned long n = 0; n < count; ++n) {
        unsigned char *block = out + n * BLOCK;
        unsigned long start = n * 492, piece = padded - start < 492 ? padded - start : 492;

        memset(block, 0, BLOCK);
        put_long(block, 0, 0x4c534547);
        put_long(block, 1, (unsigned int)(5 + piece / 4));
        put_long(block, 3, 7);
        put_long(block, 4, n == count - 1 ? NONE : (unsigned int)(first + n + 1));
        for (unsigned long i = 0; i < piece; ++i)
            block[20 + i] = start + i < length ? code[start + i] : 0;
        seal(block);
    }
    return count;
}

static const unsigned char *template_disk;
static unsigned long template_size;
static const unsigned char *fat95_code;
static unsigned long fat95_size;

static int load_templates(void)
{
    static unsigned char *disk, *fat95;
    unsigned long size;

    if (!disk) {
        disk = load(PAYLOAD "/uaefiles/diskfile_haage", &size);
        template_size = disk ? size : 0;
        fat95 = load(PAYLOAD "/uaefiles/fat95", &size);
        fat95_size = fat95 ? size : 0;
    }
    template_disk = disk;
    fat95_code = fat95;
    return disk && fat95 && template_size >= 64 * BLOCK && get_long(disk, 0) == 0x5244534b &&
           get_long(disk + BLOCK, 0) == 0x50415254 && get_long(disk + 2 * BLOCK, 0) == 0x46534844;
}

/* mkdisk.template_filesystem: the blocks from 2 on that hold the template's
 * stored file system (FastFileSystem 45.9). Returns how many, or 0. */
static unsigned long template_filesystem(unsigned char *out, unsigned long room)
{
    unsigned int last = get_long(template_disk, 38), block;
    unsigned long count, seen = 0;
    const unsigned char *header = template_disk + 2 * BLOCK;

    if (get_long(template_disk, 8) != 2 || get_long(header, 4) != NONE || last < 3 ||
        (unsigned long)(last + 1) * BLOCK > template_size || last - 1UL > room)
        return 0;
    count = last - 1UL;
    for (block = get_long(header, 18); block != NONE; block = get_long(template_disk + block * BLOCK, 4)) {
        if (block <= 2 || block > last || get_long(template_disk + block * BLOCK, 0) != 0x4c534547 || ++seen > count)
            return 0;
    }
    if (seen != last - 2UL)
        return 0;
    memcpy(out, template_disk + 2 * BLOCK, count * BLOCK);
    return count;
}

/* mkdisk.pfs3_filesystem. */
static unsigned long pfs3_filesystem(const unsigned char *code, unsigned long length, unsigned char *out,
                                     unsigned long room)
{
    static const char version[] = "Professional-File-System-III 19.2 ";
    int found = 0;

    if (length < 4 || get_long(code, 0) != 0x3f3 || 1 + (length + 3) / 4 / 123 + 1 > room)
        return 0;
    for (unsigned long i = 0; i + sizeof(version) - 1 <= length && !found; ++i)
        found = same_bytes(code + i, version, sizeof(version) - 1);
    if (!found)
        return 0;
    memcpy(out, template_disk + 2 * BLOCK, BLOCK);
    put_long(out, 4, NONE);
    put_long(out, 8, PFS3);
    put_long(out, 9, PFS3_VERSION);
    put_long(out, 10, 0x190);
    put_long(out, 15, 8192);
    put_long(out, 18, 3);
    put_long(out, 19, NONE);
    memset(out + 4 * 43, 0, 84);
    memcpy(out + 4 * 43, "pfs3aio", 7);
    seal(out);
    return 1 + segments(code, length, 3, out + BLOCK);
}

/* mkdisk.py main for one partition: the partition table of a disk of `mib`
 * MiB into the zeroed buffer `out` of `room` blocks; returns the number of
 * blocks used, or 0. */
static unsigned long partition_table(unsigned long mib, const char *name, const char *fs, long priority,
                                     unsigned char *out, unsigned long room)
{
    unsigned long cylinder_blocks = HEADS * SECTORS, cylinders = mib * MIB / BLOCK / cylinder_blocks;
    unsigned long stored = 0, after, last, first = 2;
    unsigned char *part = out + BLOCK;

    if (room < 2)
        return 0;
    if (text_equal(fs, "ffs")) {
        stored = template_filesystem(out + 2 * BLOCK, room - 2);
        if (!stored)
            return 0;
    } else if (text_equal(fs, "pfs3")) {
        unsigned long length;
        unsigned char *code = load(MEDIUM "/amithlon/install/pfs3aio", &length);

        stored = code ? pfs3_filesystem(code, length, out + 2 * BLOCK, room - 2) : 0;
        if (code)
            release(code, length);
        if (!stored)
            return 0;
    }
    memcpy(out, template_disk, BLOCK);
    put_long(out, 7, 1);
    put_long(out, 8, stored ? 2 : NONE);
    put_long(out, 16, (unsigned int)cylinders);
    put_long(out, 17, (unsigned int)SECTORS);
    put_long(out, 18, (unsigned int)HEADS);
    put_long(out, 20, (unsigned int)cylinders);
    put_long(out, 24, (unsigned int)cylinders);
    put_long(out, 25, (unsigned int)cylinders);
    put_long(out, 32, 0);
    put_long(out, 33, (unsigned int)(first * cylinder_blocks - 1));
    put_long(out, 34, (unsigned int)first);
    put_long(out, 35, (unsigned int)(cylinders - 1));
    put_long(out, 36, (unsigned int)cylinder_blocks);
    after = 2 + stored;
    last = after - 1 > 1 ? after - 1 : 1;
    put_long(out, 38, (unsigned int)last);
    seal(out);

    memcpy(part, template_disk + BLOCK, BLOCK);
    put_long(part, 4, NONE);
    put_long(part, 5, 0);
    put_name(part, 9, name);
    put_long(part, 32 + 3, (unsigned int)HEADS);
    put_long(part, 32 + 4, 1);
    put_long(part, 32 + 5, (unsigned int)SECTORS);
    put_long(part, 32 + 9, (unsigned int)first);
    put_long(part, 32 + 10, (unsigned int)(cylinders - 1));
    put_long(part, 32 + 15, 0xffffff80U);
    if (priority != 1000) {
        put_long(part, 5, 1);
        put_long(part, 32 + 15, (unsigned int)priority);
    }
    put_long(part, 32 + 16, text_equal(fs, "pfs3") ? PFS3 : FFS);
    seal(part);
    return after;
}

/* mkdisk.fat_bridge: {block number: block} for a FAT volume of `sectors`
 * sectors, as an array indexed by block number up to *count. */
static int fat_bridge(unsigned long sectors, unsigned char *out, unsigned long room, unsigned long *count)
{
    static const char version[] = "fat95 file system ";
    unsigned char *rdsk = out + BRIDGE_RDSK * BLOCK, *part = out + BRIDGE_PART * BLOCK,
                  *header = out + BRIDGE_FSHD * BLOCK;
    unsigned long n, last, at = 0;
    unsigned int major = 0, minor = 0;
    int digits_seen = 0;

    if (get_long(fat95_code, 0) != 0x3f3 || BRIDGE_FSHD + 1 + (fat95_size + 3) / 4 / 123 + 1 > room)
        return 0;
    memset(out, 0, room * BLOCK);
    n = segments(fat95_code, fat95_size, BRIDGE_FSHD + 1, out + (BRIDGE_FSHD + 1) * BLOCK);
    last = BRIDGE_FSHD + n;

    memcpy(rdsk, template_disk, BLOCK);
    put_long(rdsk, 7, (unsigned int)BRIDGE_PART);
    put_long(rdsk, 8, (unsigned int)BRIDGE_FSHD);
    put_long(rdsk, 16, (unsigned int)sectors);
    put_long(rdsk, 17, 1);
    put_long(rdsk, 18, 1);
    put_long(rdsk, 20, (unsigned int)sectors);
    put_long(rdsk, 24, (unsigned int)sectors);
    put_long(rdsk, 25, (unsigned int)sectors);
    put_long(rdsk, 32, 0);
    put_long(rdsk, 33, (unsigned int)last);
    put_long(rdsk, 34, 0);
    put_long(rdsk, 35, (unsigned int)(sectors - 1));
    put_long(rdsk, 36, 1);
    put_long(rdsk, 38, (unsigned int)last);
    seal(rdsk);

    memcpy(part, template_disk + BLOCK, BLOCK);
    put_long(part, 4, NONE);
    put_long(part, 5, 0);
    put_name(part, 9, "PC0");
    {
        const unsigned int environment[20] = {19, 128, 0, 1, 1, 1, 2, 0, 0, 0, 0, 100, 0, 0x7fffffff,
                                              0x7ffffffe, 0xffffff80U, FAT95, 1200, 0, 0};

        for (unsigned int i = 0; i < 20; ++i)
            put_long(part, 32 + i, environment[i]);
        put_long(part, 32 + 10, (unsigned int)(sectors - 1));
    }
    seal(part);

    memcpy(header, template_disk + 2 * BLOCK, BLOCK);
    put_long(header, 4, NONE);
    put_long(header, 8, FAT95);
    /* The version, as "fat95 file system 3.18 " has it. */
    for (unsigned long i = 0; i + sizeof(version) - 1 <= fat95_size; ++i)
        if (same_bytes(fat95_code + i, version, sizeof(version) - 1)) {
            at = i + sizeof(version) - 1;
            break;
        }
    if (at) {
        unsigned long end = at + 8 < fat95_size ? at + 8 : fat95_size, i = at;

        while (i < end && fat95_code[i] >= '0' && fat95_code[i] <= '9')
            major = major * 10 + (unsigned int)(fat95_code[i++] - '0');
        if (i < end && fat95_code[i] == '.' && i > at) {
            unsigned long j = ++i;

            while (i < end && fat95_code[i] >= '0' && fat95_code[i] <= '9')
                minor = minor * 10 + (unsigned int)(fat95_code[i++] - '0');
            /* Python's split(b' ') of the 8 bytes: the minor ends at a space or at the 8th byte. */
            digits_seen = i > j && (i == end || fat95_code[i] == ' ');
        }
    }
    put_long(header, 9, digits_seen ? major << 16 | minor : 0);
    put_long(header, 10, 0x190);
    put_long(header, 15, 8192);
    put_long(header, 18, (unsigned int)(BRIDGE_FSHD + 1));
    put_long(header, 19, NONE);
    seal(header);
    *count = last + 1;
    return 1;
}

/* The digest of the bridge's blocks in the order of their numbers, as
 * mkdisk.bridge_digest. */
static void bridge_digest(const unsigned char *made, unsigned long count, char hex[65])
{
    struct sha256_state state;
    unsigned char digest[32];

    sha256_init(&state);
    sha256_update(&state, made + BRIDGE_RDSK * BLOCK, BLOCK);
    sha256_update(&state, made + BRIDGE_PART * BLOCK, (count - BRIDGE_PART) * BLOCK);
    sha256_final(&state, digest);
    sha256_hex(digest, hex);
}

static int checked(const char *what, const char *name, const void *data, unsigned long length, const char *want)
{
    char hex[65];

    if (want[0] == '-')
        return 1;
    digest_of(data, length, hex);
    if (same_hex(hex, want))
        return 1;
    print("originals: %s %s came out different from the one this stick was made with: not written\n", what, name);
    ++problems;
    return 0;
}

#define TABLE_ROOM 2048UL      /* blocks: FastFileSystem 45.9 needs about 200 */

/* rdb NAME MIB DEVICE FS PRIORITY SHA256: into the first blocks of a disk
 * image that are zeros. */
static void job_rdb(char **field, int head)
{
    char path[300];
    unsigned long mib = 0, used, length;
    const char *digits = field[2];
    long priority = 1000, fd;
    unsigned char *table = allocate(TABLE_ROOM * BLOCK);
    static unsigned char now[64 * 1024];

    (void)format(path, sizeof(path), MEDIUM "/%s", field[1]);
    if (head && (!is_directory(MEDIUM "/amithlon/install") || file_size(path) >= 0)) {
        release(table, TABLE_ROOM * BLOCK);
        return;                         /* an installed disk has no installer, nor what this is made from */
    }
    mib = parse_number(&digits);
    if (!text_equal(field[5], "none")) {
        const char *p = field[5];
        int negative = *p == '-';

        if (negative)
            ++p;
        priority = (long)parse_number(&p);
        if (negative)
            priority = -priority;
    }
    if (!table)
        return;
    used = partition_table(mib, field[3], field[4], priority, table, TABLE_ROOM);
    if (!used) {
        complain("the partition table could not be made", path);
    } else if (head) {
        /* As install_files' head(): up to the last block that is not zeros, in 4 KiB. */
        length = used * BLOCK;
        while (length && !table[length - 1])
            --length;
        length = (length + 4095) / 4096 * 4096;
        if (length > TABLE_ROOM * BLOCK)
            length = TABLE_ROOM * BLOCK;
        if (checked("the partition table", field[1], table, length, field[6]) && store(path, table, length, 0644))
            print("originals: made %s\n", field[1]);
    } else if ((fd = sys(__NR_open, path, O_RDWR)) >= 0) {
        if (read_at(fd, now, sizeof(now), 0) == (long)sizeof(now) && all_zeros(now, sizeof(now))) {
            memcpy(now, table, used * BLOCK < sizeof(now) ? used * BLOCK : sizeof(now));
            if (checked("the partition table of", field[1], now, sizeof(now), field[6]) &&
                write_at(fd, table, used * BLOCK, 0) && sys(__NR_fsync, fd) == 0)
                print("originals: made the partition table of %s\n", field[1]);
        }
        (void)sys(__NR_close, fd);
    }
    release(table, TABLE_ROOM * BLOCK);
}

static unsigned long medium_disk_device(char *disk, unsigned long size);

/* bridge WHERE SECTORS SHA256: into a FAT volume's reserved sectors that are
 * zeros (mkdisk.fat_volume). */
static void job_bridge(char **field)
{
    char path[300];
    const char *digits = field[2];
    unsigned long sectors = parse_number(&digits), count = 0, reserved;
    unsigned char *made = allocate(TABLE_ROOM * BLOCK), boot[BLOCK];
    long fd = -1;
    int written = 0, free_room = 1;

    if (!made)
        return;
    if (text_starts(field[1], "partition:")) {
        char disk[32];
        unsigned long device = 0;

        (void)medium_disk_device(disk, sizeof(disk));
        scan_blocks();
        for (unsigned int i = 0; i < block_count && !device; ++i)
            if (text_equal(blocks[i].label, field[1] + 10) && text_equal(blocks[i].disk, disk))
                device = blocks[i].device;
        (void)format(path, sizeof(path), "/originals-exchange");
        (void)sys(__NR_unlink, path);
        if (device && sys(__NR_mknod, path, S_IFBLK | 0600, device) == 0)
            fd = sys(__NR_open, path, O_RDWR);
    } else {
        (void)format(path, sizeof(path), MEDIUM "/%s", field[1]);
        fd = sys(__NR_open, path, O_RDWR);
    }
    if (fd < 0) {
        release(made, TABLE_ROOM * BLOCK);
        return;
    }
    if (read_at(fd, boot, BLOCK, 0) == (long)BLOCK && fat_bridge(sectors, made, TABLE_ROOM, &count)) {
        char hex[65];
        static unsigned char now[TABLE_ROOM * BLOCK];

        reserved = (unsigned long)boot[14] | (unsigned long)boot[15] << 8;
        bridge_digest(made, count, hex);
        if (count > reserved || read_at(fd, now, count * BLOCK, 0) != (long)(count * BLOCK)) {
            complain("the FAT volume has no room for the blocks of PC0:", field[1]);
        } else {
            /* Already there? */
            char there[65];

            bridge_digest(now, count, there);
            if (same_hex(there, hex))
                written = 2;
            free_room = all_zeros(now + BRIDGE_RDSK * BLOCK, BLOCK) &&
                        all_zeros(now + BRIDGE_PART * BLOCK, (count - BRIDGE_PART) * BLOCK);
            if (!written && free_room && (field[3][0] == '-' || same_hex(hex, field[3]))) {
                written = write_at(fd, made + BRIDGE_RDSK * BLOCK, BLOCK, BRIDGE_RDSK * BLOCK) &&
                          write_at(fd, made + BRIDGE_PART * BLOCK, (count - BRIDGE_PART) * BLOCK,
                                   BRIDGE_PART * BLOCK) && sys(__NR_fsync, fd) == 0;
                if (written)
                    print("originals: %s is now PC0: for the Amiga\n", field[1]);
            } else if (!written && free_room) {
                print("originals: the blocks of PC0: came out different from the ones this stick was made "
                      "with: not written\n");
                ++problems;
            }
        }
    }
    (void)sys(__NR_close, fd);
    release(made, TABLE_ROOM * BLOCK);
}

/* --- the stick's disk ---------------------------------------------------------- */

/* The name of the disk the medium is on, from /medium-device (diskinit.c). */
static unsigned long medium_disk_device(char *disk, unsigned long size)
{
    struct stat status;

    disk[0] = 0;
    if (sys(__NR_stat, "/medium-device", &status))
        return 0;
    scan_blocks();
    for (unsigned int i = 0; i < block_count; ++i)
        if (blocks[i].device == (unsigned long)status.st_rdev) {
            (void)format(disk, (unsigned int)size, "%s", blocks[i].disk);
            return blocks[i].device;
        }
    return 0;
}

/* Mounts the exchange partition, PC0:, on /exchange: the one of these
 * names on the medium's disk. */
static int mount_exchange(const char *names)
{
    char disk[32];
    unsigned long device = 0;

    (void)medium_disk_device(disk, sizeof(disk));
    if (!disk[0])
        return 0;
    for (unsigned int i = 0; i < block_count && !device; ++i) {
        const char *name = names;

        if (!text_equal(blocks[i].disk, disk))
            continue;
        while (*name && !device) {
            char one[40];
            unsigned int n = 0;

            while (*name && *name != ',' && n < sizeof(one) - 1)
                one[n++] = *name++;
            one[n] = 0;
            if (*name == ',')
                ++name;
            if (text_equal(blocks[i].label, one))
                device = blocks[i].device;
        }
    }
    (void)sys(__NR_unlink, "/exchange-device");
    (void)sys(__NR_mkdir, EXCHANGE, 0755);
    return device && sys(__NR_mknod, "/exchange-device", S_IFBLK | 0600, device) == 0 &&
           sys(__NR_mount, "/exchange-device", EXCHANGE, "vfat", MS_NOATIME | MS_NODEV | MS_NOSUID | MS_NOEXEC,
               "flush") == 0;
}

/* --- 4. the setup -------------------------------------------------------------- */

#define SOURCES 4

static struct {
    char name[16];
    unsigned char *data;
    unsigned long size;
} sources[SOURCES];
static unsigned int source_count;
static unsigned char *lha_work;

static unsigned char *update_data;
static unsigned long update_size;

/* A member of an LHA archive in memory, in memory of its own. */
static unsigned char *lha_member(const unsigned char *archive_data, unsigned long archive_size, const char *name,
                                 unsigned long *size)
{
    struct lha archive;
    struct lha_entry entry;
    int result;

    if (!lha_work && !(lha_work = allocate(LHA_WORK_SIZE)))
        return 0;
    lha_open(&archive, archive_data, archive_size);
    while ((result = lha_next(&archive, &entry)) == 1) {
        unsigned char *data;
        long length;

        if (!text_equal(entry.name, name))
            continue;
        data = allocate(entry.size);
        length = data ? lha_extract(&entry, data, entry.size, lha_work, LHA_WORK_SIZE) : -1;
        if (length != (long)entry.size) {
            release(data, entry.size);
            return 0;
        }
        *size = entry.size;
        return data;
    }
    return 0;
}

/* A member of a source of setup.list: "cd", "update", or one of its
 * "source" lines. */
static unsigned char *member(const char *source, const char *name, unsigned long *size)
{
    if (text_equal(source, "cd"))
        return cd_file(name, size);
    if (text_equal(source, "update"))
        return update_data ? lha_member(update_data, update_size, name, size) : 0;
    for (unsigned int i = 0; i < source_count; ++i)
        if (text_equal(sources[i].name, source))
            return sources[i].data ? lha_member(sources[i].data, sources[i].size, name, size) : 0;
    return 0;
}

static int hex_value(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Applies mksetupcd.edit_script's "OFFSET:DELETE:HEX,..." to the original,
 * into out (of `room` bytes). Returns the length, or -1. */
static long apply_edits(const unsigned char *original, unsigned long length, const char *edits, unsigned char *out,
                        unsigned long room)
{
    unsigned long from = 0, to = 0;

    if (edits[0] == '-' && !edits[1]) {
        if (length > room)
            return -1;
        memcpy(out, original, length);
        return (long)length;
    }
    for (const char *p = edits; *p;) {
        unsigned long offset = parse_number(&p), remove;

        if (*p++ != ':')
            return -1;
        remove = parse_number(&p);
        if (*p++ != ':' || offset < from || offset + remove > length || to + offset - from > room)
            return -1;
        memcpy(out + to, original + from, offset - from);
        to += offset - from;
        from = offset + remove;
        while (*p && *p != ',') {
            int high = hex_value(p[0]), low = p[1] ? hex_value(p[1]) : -1;

            if (high < 0 || low < 0 || to >= room)
                return -1;
            out[to++] = (unsigned char)(high << 4 | low);
            p += 2;
        }
        if (*p == ',')
            ++p;
    }
    if (to + length - from > room)
        return -1;
    memcpy(out + to, original + from, length - from);
    return (long)(to + length - from);
}

/* Copies this project's files of the setup, amithlon/setup/files, into the
 * drawer. */
struct copying {
    char from[400], to[400];
};

static int copy_tree(void *context, const char *name, int is_dir)
{
    struct copying *c = context, inner;
    unsigned long length;
    unsigned char *data;

    (void)format(inner.from, sizeof(inner.from), "%s/%s", c->from, name);
    (void)format(inner.to, sizeof(inner.to), "%s/%s", c->to, name);
    if (is_dir || is_directory(inner.from)) {
        (void)sys(__NR_mkdir, inner.to, 0755);
        return each_name(inner.from, copy_tree, &inner);
    }
    data = load(inner.from, &length);
    if (!data) {
        complain("cannot read", inner.from);
        return 1;
    }
    {
        int done = store(inner.to, data, length, 0755);

        release(data, length);
        return !done;
    }
}

static int remove_tree(void *context, const char *name, int is_dir)
{
    char path[400];

    (void)format(path, sizeof(path), "%s/%s", (const char *)context, name);
    if (is_dir || is_directory(path)) {
        (void)each_name(path, remove_tree, path);
        (void)sys(__NR_rmdir, path);
    } else {
        (void)sys(__NR_unlink, path);
    }
    return 0;
}

/* Splits a line at its tabs; returns the number of fields. */
static unsigned int fields(char *line, char **field, unsigned int most)
{
    unsigned int n = 0;

    while (n < most) {
        field[n++] = line;
        while (*line && *line != '\t')
            ++line;
        if (!*line)
            break;
        *line++ = 0;
    }
    return n;
}

/* Is the drawer there, with every file of setup.list at its length? */
static int setup_complete(char *list)
{
    char *field[8];

    if (!is_directory(DRAWER))
        return 0;
    for (char *line = list; *line;) {
        char *end = line, saved, path[400];

        while (*end && *end != '\n')
            ++end;
        saved = *end;
        *end = 0;
        {
            char copy[1024];

            (void)format(copy, sizeof(copy), "%s", line);
            if (fields(copy, field, 8) == 7 && text_equal(field[0], "file")) {
                const char *digits = field[4];

                (void)format(path, sizeof(path), DRAWER "/%s", field[3]);
                if (file_size(path) != (long)parse_number(&digits)) {
                    *end = saved;
                    return 0;
                }
            }
        }
        *end = saved;
        line = *end ? end + 1 : end;
    }
    return 1;
}

static void make_setup(void)
{
    static char list[256 * 1024];
    long length = read_text(SETUP "/setup.list", list, sizeof(list));
    struct copying top;
    int failed = 0;
    unsigned int made = 0;

    if (length <= 0)
        return;
    if (file_size(RENEW) < 0 && setup_complete(list))
        return;
    if (!find_update()) {
        print("originals: no Amithlon 1.31 update on the stick (AmithlonUpdate131.lha): PC0:AmithlonSetup, with "
              "the sound and network drivers and the emulator's patches, is made when it is there\n");
        return;
    }
    update_data = load(UPDATE, &update_size);
    print("originals: making PC0:AmithlonSetup\n");
    (void)each_name(DRAWER_NEW, remove_tree, DRAWER_NEW);
    (void)sys(__NR_rmdir, DRAWER_NEW);
    (void)sys(__NR_mkdir, DRAWER_NEW, 0755);
    (void)format(top.from, sizeof(top.from), SETUP "/files");
    (void)format(top.to, sizeof(top.to), DRAWER_NEW);
    failed = each_name(top.from, copy_tree, &top);

    for (char *line = list; *line && !failed;) {
        char *end = line, *field[8];
        unsigned int n;

        while (*end && *end != '\n')
            ++end;
        if (*end)
            *end++ = 0;
        n = fields(line, field, 8);
        if (text_equal(field[0], "source") && n == 4 && source_count < SOURCES) {
            unsigned long size = 0;

            (void)format(sources[source_count].name, sizeof(sources[0].name), "%s", field[1]);
            sources[source_count].data = member(field[2], field[3], &size);
            sources[source_count].size = size;
            if (!sources[source_count].data) {
                complain("not found in the CD or the update", field[3]);
                failed = 1;
            }
            ++source_count;
        } else if (text_equal(field[0], "file") && n == 7) {
            unsigned long size = 0, room;
            const char *digits = field[4];
            unsigned char *original = member(field[1], field[2], &size), *result;
            long made_length;
            char path[400];

            room = parse_number(&digits);
            result = original ? allocate(room) : 0;
            made_length = result ? apply_edits(original, size, field[6], result, room) : -1;
            if (!original) {
                complain("not found in the CD or the update", field[2]);
                failed = 1;
            } else if (made_length != (long)room || !checked("the setup file", field[3], result, room, field[5])) {
                complain("not the file this setup was made for", field[2]);
                failed = 1;
            } else {
                (void)format(path, sizeof(path), DRAWER_NEW "/%s", field[3]);
                failed = !store(path, result, room, 0755);
                ++made;
            }
            release(original, size);
            release(result, room);
        }
        line = end;
    }
    for (unsigned int i = 0; i < source_count; ++i)
        release(sources[i].data, sources[i].size);
    source_count = 0;
    release(update_data, update_size);
    update_data = 0;
    if (failed) {
        (void)each_name(DRAWER_NEW, remove_tree, DRAWER_NEW);
        (void)sys(__NR_rmdir, DRAWER_NEW);
        complain("PC0:AmithlonSetup was not made", "");
        return;
    }
    (void)each_name(DRAWER, remove_tree, DRAWER);
    (void)sys(__NR_rmdir, DRAWER);
    if (sys(__NR_rename, DRAWER_NEW, DRAWER))
        complain("could not name the drawer", DRAWER);
    else {
        (void)sys(__NR_unlink, RENEW);
        print("originals: PC0:AmithlonSetup is ready (%u files from the CD and the update); in an Amiga Shell: "
              "execute PC0:AmithlonSetup/install\n", made);
    }
}

/* --- the jobs ------------------------------------------------------------------ */

static void no_cd(void)
{
    print("\n"
          "  This stick has nothing of Amithlon or AmigaOS on it yet.\n"
          "\n"
          "  Copy the image of your AmigaOS XL CD (for example \"AmigaOS XL.iso\")\n"
          "  and the Amithlon 1.31 update (AmithlonUpdate131.lha) onto the drive\n"
          "  named AMITHLON of this stick, with any computer, and start again.\n"
          "  A CD drive with the AmigaOS XL CD in it does instead of the image.\n"
          "\n"
          "  The PC switches itself off in 60 seconds.\n\n");
    sleep_ms(60000);
    power_off();
}

int main(void)
{
    static char list[8192];
    long length = read_text(LIST, list, sizeof(list));
    char *field[8];

    if (length <= 0)
        return 0;               /* not a prebuilt stick */
    if (!read_digests()) {
        print("originals: /payload.sha256 is missing from the start image\n");
        return 1;
    }
    if (!place_payload(0)) {
        if (!find_cd()) {
            /* The updater starts no Amiga, and the disk has these files. */
            if (boot_option("amithlon.install=update"))
                return 0;
            no_cd();
        }
        if (!extract_payload() || !place_payload(1)) {
            print("originals: the emulator's files could not be made: see above. Amithlon cannot start\n");
            sleep_ms(30000);
            power_off();
        }
        print("originals: the emulator's files are in place\n");
    }
    keep_cd();

    if (load_templates()) {
        for (char *line = list; *line;) {
            char *end = line, saved;
            unsigned int n;
            char copy[512];

            while (*end && *end != '\n')
                ++end;
            saved = *end;
            *end = 0;
            (void)format(copy, sizeof(copy), "%s", line);
            *end = saved;
            line = *end ? end + 1 : end;
            n = fields(copy, field, 8);
            if (text_equal(field[0], "boot") && n == 2) {
                char path[300];

                (void)format(path, sizeof(path), MEDIUM "/%s", field[1]);
                if (file_size(path) < 0 && store(path, template_disk, template_size, 0644))
                    print("originals: made %s, the Amiga's boot disk\n", field[1]);
            } else if ((text_equal(field[0], "rdb") || text_equal(field[0], "rdbhead")) && n == 7) {
                job_rdb(field, field[0][3] == 'h');
            } else if (text_equal(field[0], "bridge") && n == 4) {
                job_bridge(field);
            } else if (text_equal(field[0], "exchange") && n == 2) {
                if (mount_exchange(field[1])) {
                    make_setup();
                    (void)sys(__NR_sync);
                    (void)sys(__NR_umount2, EXCHANGE, 0);
                } else {
                    print("originals: no exchange partition (PC0:) on this disk: no setup is made\n");
                }
            }
        }
    } else {
        complain("the boot disk or FAT95 is missing from amithlon/payload", "");
    }
    if (cd_fd >= 0)
        (void)sys(__NR_close, cd_fd);
    (void)sys(__NR_sync);
    if (problems)
        print("originals: %d problem%s, see above\n", problems, problems == 1 ? "" : "s");
    return problems ? 1 : 0;
}
