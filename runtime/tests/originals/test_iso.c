/* SPDX-License-Identifier: GPL-2.0-only */
/* Host tests of userspace/originals/iso9660.h, run by run_iso_lha.sh.
 *
 *   test_iso info IMAGE              what iso_open() found
 *   test_iso cat IMAGE PATH          the file, to standard output
 *   test_iso walk IMAGE [HOW]        "d|- SIZE PATH" for everything, depth first;
 *                                    HOW: "check" looks every path up again,
 *                                    "joliet" or "plain" ignore Rock Ridge
 *                                    (and Joliet) names
 *   test_iso synthetic               a small image made here, with the Rock
 *                                    Ridge cases the CD does not have: names
 *                                    in several NM entries and continuation
 *                                    areas, a loop of them, names the same
 *                                    but for case, relocated directories, a
 *                                    directory of two sectors, several extents
 *   test_iso fuzz IMAGE COUNT SEED   damaged and cut-short copies: iso_open(),
 *                                    a walk of the tree and some lookups
 *
 * The image is the user's: it is only read.
 */
#include "../../userspace/originals/iso9660.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int image = -1;

static long read_image(void *context, void *buffer, unsigned long length, unsigned long long offset)
{
    (void)context;
    return (long)pread(image, buffer, length, (off_t)offset);
}

static void open_image(const char *path)
{
    image = open(path, O_RDONLY);
    if (image < 0) {
        perror(path);
        exit(2);
    }
}

static struct iso iso;

static void start(iso_read_fn read, void *context)
{
    int result = iso_open(&iso, read, context);

    if (result) {
        fprintf(stderr, "iso_open: %d\n", result);
        exit(1);
    }
}

static int cat(const char *path)
{
    struct iso_file file;
    int result = iso_lookup(&iso, path, &file);
    static unsigned char buffer[1 << 20];

    if (result) {
        fprintf(stderr, "%s: %d\n", path, result);
        return 1;
    }
    for (unsigned long long done = 0; done < file.size;) {
        unsigned long length = file.size - done < sizeof buffer ? (unsigned long)(file.size - done) : sizeof buffer;

        if (read_image(NULL, buffer, length, file.offset + done) != (long)length ||
            fwrite(buffer, 1, length, stdout) != length)
            return 1;
        done += length;
    }
    return 0;
}

struct walk {
    char path[4096];
    unsigned long length;
    int depth;
    unsigned long entries;
    int print;
    int check_lookup;
};

static int walk_entry(void *ctx, const char *name, const struct iso_file *file)
{
    struct walk *walk = ctx;
    unsigned long before = walk->length, length = strlen(name);
    int result = 0;

    if (++walk->entries > 200000 || before + length + 2 > sizeof walk->path)
        return 1;
    if (before)
        walk->path[walk->length++] = '/';
    memcpy(walk->path + walk->length, name, length + 1);
    walk->length += length;
    if (walk->print)
        printf("%c %llu %s\n", file->directory ? 'd' : '-', file->size, walk->path);
    if (walk->check_lookup) {
        struct iso_file found;

        /* Names that are the same but for case find the first of them. */
        if (iso_lookup(&iso, walk->path, &found) || found.size != file->size || found.offset != file->offset)
            fprintf(stderr, "lookup differs: %s\n", walk->path);
    }
    if (file->directory && walk->depth < 32) {
        ++walk->depth;
        result = iso_list(&iso, file, walk_entry, walk);
        --walk->depth;
        if (result < 0 && walk->print)
            fprintf(stderr, "%s: error %d\n", walk->path, result);
    }
    walk->length = before;
    walk->path[before] = 0;
    return result > 0 ? result : 0;
}

static int do_walk(int check)
{
    static struct walk walk;
    int result;

    walk.print = 1;
    walk.check_lookup = check;
    result = iso_list(&iso, NULL, walk_entry, &walk);
    if (result < 0)
        fprintf(stderr, "root: error %d\n", result);
    return result != 0;
}

/* Damage: bytes changed in the sectors that matter, or the image cut short,
 * or nothing but noise. */
#define MAX_FLIPS 256
static struct {
    unsigned long long cut;
    int noise;
    unsigned long flips;
    unsigned long long at[MAX_FLIPS];
    unsigned char value[MAX_FLIPS];
} damage;

static unsigned long long seed;

static unsigned long long random_number(unsigned long long below)
{
    seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
    return below ? (seed >> 17) % below : 0;
}

static long read_damaged(void *context, void *buffer, unsigned long length, unsigned long long offset)
{
    long got;
    unsigned char *bytes = buffer;

    (void)context;
    if (damage.noise) {
        for (unsigned long i = 0; i < length; ++i) {
            unsigned long long x = (offset + i) * 0x9e3779b97f4a7c15ULL ^ (unsigned long long)damage.noise;

            bytes[i] = (unsigned char)(x >> 29);
            /* Some structure: volume descriptors as they should start. */
            if ((offset + i) % ISO_SECTOR >= 1 && (offset + i) % ISO_SECTOR <= 5 && (offset + i) < 20 * ISO_SECTOR)
                bytes[i] = (unsigned char)"xCD001"[(offset + i) % ISO_SECTOR];
        }
        return (long)length;
    }
    if (offset >= damage.cut)
        return 0;
    if (offset + length > damage.cut)
        length = (unsigned long)(damage.cut - offset);
    got = read_image(NULL, buffer, length, offset);
    if (got <= 0)
        return got;
    for (unsigned long i = 0; i < damage.flips; ++i)
        if (damage.at[i] >= offset && damage.at[i] < offset + (unsigned long)got)
            bytes[damage.at[i] - offset] = damage.value[i];
    return got;
}

/* The sectors of the volume descriptors and of every directory, found by a
 * walk of the image as it is. */
static unsigned long long sectors[65536];
static unsigned long sector_count;

static int collect(void *ctx, const char *name, const struct iso_file *file)
{
    (void)name;
    if (!file->directory)
        return 0;
    for (unsigned long long at = 0; at < file->size && sector_count < 65536; at += ISO_SECTOR)
        sectors[sector_count++] = file->offset + at;
    return iso_list(&iso, file, collect, ctx) < 0;
}

static int fuzz(unsigned long count, unsigned long long first_seed)
{
    static const char *paths[] = { "isolinux/bigird.gz", "Contribution/AmigaOS 3.9/AHI5/User/L/AHI-Handler",
                                   "OS-Version3.9/OS3.9-Install.lha", "a/b/c/d", "" };
    unsigned long long size = (unsigned long long)lseek(image, 0, SEEK_END);
    unsigned long opened = 0, found = 0, entries = 0;
    double begin;

    start(read_image, NULL);
    for (unsigned long i = 16; i < 20; ++i)
        sectors[sector_count++] = i * ISO_SECTOR;
    for (unsigned long long at = 0; at < iso.root.size; at += ISO_SECTOR)
        sectors[sector_count++] = iso.root.offset + at;
    iso_list(&iso, NULL, collect, NULL);
    printf("fuzz: %lu sectors of descriptors and directories\n", sector_count);
    seed = first_seed;
    begin = (double)clock();
    for (unsigned long run = 0; run < count; ++run) {
        unsigned long kind = (unsigned long)random_number(6);
        static struct walk walk;
        struct iso_file file;

        memset(&damage, 0, sizeof damage);
        damage.cut = size;
        if (kind == 0)
            damage.cut = random_number(sector_count ? sectors[random_number(sector_count)] + ISO_SECTOR : size);
        else if (kind == 1)
            damage.noise = (int)random_number(1u << 30) + 1;
        else {
            damage.flips = 1 + (unsigned long)random_number(kind == 5 ? MAX_FLIPS : 16);
            for (unsigned long k = 0; k < damage.flips; ++k) {
                damage.at[k] = sectors[random_number(sector_count)] + random_number(ISO_SECTOR);
                damage.value[k] = (unsigned char)random_number(256);
            }
        }
        if (iso_open(&iso, read_damaged, NULL))
            continue;
        ++opened;
        memset(&walk, 0, sizeof walk);
        iso_list(&iso, NULL, walk_entry, &walk);
        entries += walk.entries;
        for (unsigned int p = 0; p < sizeof paths / sizeof *paths; ++p)
            if (!iso_lookup(&iso, paths[p], &file))
                ++found;
    }
    printf("fuzz: %lu runs, %lu opened, %lu entries walked, %lu lookups found, %.1f s\n", count, opened, entries,
           found, ((double)clock() - begin) / CLOCKS_PER_SEC);
    return 0;
}

/* --- The synthetic image --- */
static unsigned char memory[40 * ISO_SECTOR];

static long read_memory(void *context, void *buffer, unsigned long length, unsigned long long offset)
{
    (void)context;
    if (offset >= sizeof memory)
        return 0;
    if (offset + length > sizeof memory)
        length = (unsigned long)(sizeof memory - offset);
    memcpy(buffer, memory + offset, length);
    return (long)length;
}

static void put_both32(unsigned char *p, unsigned int v)
{
    for (int i = 0; i < 4; ++i) {
        p[i] = (unsigned char)(v >> (8 * i));
        p[7 - i] = (unsigned char)(v >> (8 * i));
    }
}

/* Writes a directory record at P; returns its length. */
static unsigned int record(unsigned char *p, unsigned int extent, unsigned int size, unsigned int flags,
                           const char *name, unsigned int name_length, const unsigned char *su, unsigned int su_length)
{
    unsigned int length = 33 + name_length + (name_length % 2 ? 0 : 1) + su_length;

    length += length & 1;
    memset(p, 0, length);
    p[0] = (unsigned char)length;
    put_both32(p + 2, extent);
    put_both32(p + 10, size);
    p[25] = (unsigned char)flags;
    p[28] = 1;
    p[32] = (unsigned char)name_length;
    memcpy(p + 33, name, name_length);
    memcpy(p + 33 + name_length + (name_length % 2 ? 0 : 1), su, su_length);
    return length;
}

/* SUSP entries. */
static unsigned int nm(unsigned char *p, unsigned int flags, const char *name)
{
    unsigned int length = (unsigned int)strlen(name);

    p[0] = 'N', p[1] = 'M', p[2] = (unsigned char)(5 + length), p[3] = 1, p[4] = (unsigned char)flags;
    memcpy(p + 5, name, length);
    return 5 + length;
}

static unsigned int ce(unsigned char *p, unsigned int block, unsigned int offset, unsigned int length)
{
    memset(p, 0, 28);
    p[0] = 'C', p[1] = 'E', p[2] = 28, p[3] = 1;
    put_both32(p + 4, block);
    put_both32(p + 12, offset);
    put_both32(p + 20, length);
    return 28;
}

static unsigned int simple(unsigned char *p, char a, char b, unsigned int value)
{
    memset(p, 0, 12);
    p[0] = (unsigned char)a, p[1] = (unsigned char)b, p[2] = 12, p[3] = 1;
    put_both32(p + 4, value);
    return 12;
}

static int expect(const char *path, int result, unsigned int extent, unsigned long long size)
{
    struct iso_file file;
    int got = iso_lookup(&iso, path, &file);

    if (got != result || (!got && (file.offset != (unsigned long long)extent * ISO_SECTOR || file.size != size))) {
        printf("FAIL synthetic: \"%s\": %d, at %llu, %llu bytes\n", path, got, file.offset / ISO_SECTOR, file.size);
        return 1;
    }
    return 0;
}

static int synthetic(void)
{
    unsigned char su[256], *root = memory + 20 * ISO_SECTOR, *pvd = memory + 16 * ISO_SECTOR;
    unsigned int at = 0, n, failures = 0;
    static const unsigned char dot = 0, dotdot = 1;
    char name[32];
    struct walk *walk = calloc(1, sizeof *walk);

    pvd[0] = 1;
    memcpy(pvd + 1, "CD001", 5);
    pvd[6] = 1;
    record(pvd + 156, 20, ISO_SECTOR, 2, (const char *)&dot, 1, su, 0);
    pvd[ISO_SECTOR] = 255;
    memcpy(pvd + ISO_SECTOR + 1, "CD001", 5);

    /* ".", with SP and a skip of 0; then "..". */
    su[0] = 'S', su[1] = 'P', su[2] = 7, su[3] = 1, su[4] = 0xbe, su[5] = 0xef, su[6] = 0;
    at += record(root + at, 20, ISO_SECTOR, 2, (const char *)&dot, 1, su, 7);
    at += record(root + at, 20, ISO_SECTOR, 2, (const char *)&dotdot, 1, su, 0);
    /* A name in two NM entries. */
    n = nm(su, 1, "Long Name ");
    n += nm(su + n, 0, "Part Two.txt");
    at += record(root + at, 30, 5, 0, "A.;1", 4, su, n);
    /* A name begun in the record, continued in a continuation area that
     * points to another. */
    n = nm(su, 1, "Start ");
    n += ce(su + n, 21, 100, 50);
    at += record(root + at, 31, 6, 0, "B.;1", 4, su, n);
    n = nm(memory + 21 * ISO_SECTOR + 100, 1, "In CE ");
    ce(memory + 21 * ISO_SECTOR + 100 + n, 22, 7, 40);
    nm(memory + 22 * ISO_SECTOR + 7, 0, "Twice");
    /* Continuation areas in a loop: must end. */
    n = ce(su, 21, 300, 28);
    at += record(root + at, 32, 7, 0, "LOOP.;1", 7, su, n);
    ce(memory + 21 * ISO_SECTOR + 300, 21, 300, 28);
    /* The same name but for case. */
    n = nm(su, 0, "Same");
    at += record(root + at, 33, 8, 0, "SAME.;1", 7, su, n);
    n = nm(su, 0, "SAME");
    at += record(root + at, 34, 9, 0, "SAME_1.;1", 9, su, n);
    /* A directory of two sectors, the first padded out. */
    n = nm(su, 0, "Sub Dir");
    at += record(root + at, 23, 2 * ISO_SECTOR, 2, "SUB_DIR", 7, su, n);
    /* A relocated directory: shown where its CL entry is, not in rr_moved. */
    n = nm(su, 0, "deep");
    n += simple(su + n, 'C', 'L', 26);
    at += record(root + at, 0, 0, 0, "DEEP", 4, su, n);
    n = nm(su, 0, "rr_moved");
    at += record(root + at, 27, ISO_SECTOR, 2, "RR_MOVED", 8, su, n);
    /* Several extents: left out of lists, an error to look up. */
    n = nm(su, 0, "multi");
    at += record(root + at, 35, 10, 0x80, "MULTI.;1", 8, su, n);
    at += record(root + at, 35, 10, 0, "MULTI.;1", 8, su, n);
    /* No NM: the plain name. */
    at += record(root + at, 36, 11, 0, "PLAIN.TXT;1", 11, su, 0);

    /* The two sectors of "Sub Dir". */
    {
        unsigned char *sub = memory + 23 * ISO_SECTOR;
        unsigned int s = 0, i = 0;

        s += record(sub + s, 23, 2 * ISO_SECTOR, 2, (const char *)&dot, 1, su, 0);
        s += record(sub + s, 20, ISO_SECTOR, 2, (const char *)&dotdot, 1, su, 0);
        while (s + 60 < ISO_SECTOR) {
            snprintf(name, sizeof name, "file %02u", i++);
            n = nm(su, 0, name);
            s += record(sub + s, 37, i, 0, "F", 1, su, n);
        }
        n = nm(su, 0, "In The Second Sector");
        record(sub + ISO_SECTOR, 38, 12, 0, "SECOND", 6, su, n);
    }
    /* rr_moved holds "deep", marked RE; "deep" holds a file. */
    {
        unsigned char *moved = memory + 27 * ISO_SECTOR, *deep = memory + 26 * ISO_SECTOR;
        unsigned int s = 0;

        s += record(moved + s, 27, ISO_SECTOR, 2, (const char *)&dot, 1, su, 0);
        s += record(moved + s, 20, ISO_SECTOR, 2, (const char *)&dotdot, 1, su, 0);
        n = nm(su, 0, "deep");
        su[n] = 'R', su[n + 1] = 'E', su[n + 2] = 4, su[n + 3] = 1;
        record(moved + s, 26, ISO_SECTOR, 2, "DEEP", 4, su, n + 4);
        s = 0;
        s += record(deep + s, 26, ISO_SECTOR, 2, (const char *)&dot, 1, su, 0);
        s += record(deep + s, 27, ISO_SECTOR, 2, (const char *)&dotdot, 1, su, 0);
        n = nm(su, 0, "inside");
        record(deep + s, 39, 13, 0, "INSIDE", 6, su, n);
    }

    start(read_memory, NULL);
    if (!iso.rock_ridge) {
        printf("FAIL synthetic: no Rock Ridge\n");
        return 1;
    }
    failures += expect("Long Name Part Two.txt", 0, 30, 5);
    failures += expect("long name part two.TXT", 0, 30, 5);
    failures += expect("Start In CE Twice", 0, 31, 6);
    failures += expect("LOOP", 0, 32, 7);
    failures += expect("Same", 0, 33, 8);
    failures += expect("SAME", 0, 34, 9);
    failures += expect("same", 0, 33, 8);
    failures += expect("Sub Dir/file 03", 0, 37, 4);
    failures += expect("sub dir/In The Second Sector", 0, 38, 12);
    failures += expect("/Sub Dir//in the second sector", 0, 38, 12);
    failures += expect("Sub Dir", 0, 23, 2 * ISO_SECTOR);
    failures += expect("deep/inside", 0, 39, 13);
    failures += expect("rr_moved/deep", ISO_ERROR_NOT_FOUND, 0, 0);
    failures += expect("multi", ISO_ERROR_UNSUPPORTED, 0, 0);
    failures += expect("plain.txt", 0, 36, 11);
    failures += expect("PLAIN.TXT;1", ISO_ERROR_NOT_FOUND, 0, 0);
    failures += expect("Long Name Part Two.txt/x", ISO_ERROR_NOT_DIRECTORY, 0, 0);
    failures += expect("nothing", ISO_ERROR_NOT_FOUND, 0, 0);
    failures += expect("", 0, 20, ISO_SECTOR);
    walk->print = 1;
    if (iso_list(&iso, NULL, walk_entry, walk) || walk->entries != 53) {
        printf("FAIL synthetic: list: %lu entries, not 53\n", walk->entries);
        ++failures;
    }
    printf("synthetic: %u failures\n", failures);
    free(walk);
    return failures != 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "synthetic"))
        return synthetic();
    if (argc < 3) {
        fprintf(stderr, "usage: see the top of test_iso.c\n");
        return 2;
    }
    open_image(argv[2]);
    if (!strcmp(argv[1], "fuzz") && argc >= 5)
        return fuzz(strtoul(argv[3], NULL, 0), strtoull(argv[4], NULL, 0));
    start(read_image, NULL);
    if (!strcmp(argv[1], "info")) {
        printf("root at %llu, %llu bytes; joliet %d (root at %llu, %llu bytes); rock ridge %d, skip %u\n",
               iso.root.offset, iso.root.size, iso.joliet, iso.joliet_root.offset, iso.joliet_root.size,
               iso.rock_ridge, iso.susp_skip);
        return 0;
    }
    if (!strcmp(argv[1], "cat") && argc >= 4)
        return cat(argv[3]);
    if (!strcmp(argv[1], "walk")) {
        const char *how = argc > 3 ? argv[3] : "";

        if (!strcmp(how, "joliet") || !strcmp(how, "plain"))
            iso.rock_ridge = 0;
        if (!strcmp(how, "plain"))
            iso.joliet = 0;
        return do_walk(!strcmp(how, "check"));
    }
    fprintf(stderr, "usage: see the top of test_iso.c\n");
    return 2;
}
