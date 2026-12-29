/* SPDX-License-Identifier: GPL-2.0-only */
/* Host tests of userspace/originals/lha.h, run by run_iso_lha.sh.
 *
 *   test_lha extract ARCHIVE OUTDIR [MEMBER]  unpacks every member into OUTDIR
 *                                             (names made UTF-8 from Latin-1),
 *                                             of MEMBER of ARCHIVE if given
 *   test_lha list ARCHIVE [MEMBER]            level, method, sizes, name
 *   test_lha levels ARCHIVE [MEMBER]          rewrites every member with level 1
 *                                             and level 2 headers and checks they
 *                                             unpack the same
 *   test_lha fuzz ARCHIVE COUNT SEED [MEMBER] truncated and damaged copies, the
 *                                             headers rewritten to levels 0, 1, 2
 *
 * The archives are the user's: nothing of them is kept.
 */
#include "../../userspace/originals/lha.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static unsigned char *load(const char *path, unsigned long *size)
{
    FILE *file = fopen(path, "rb");
    unsigned char *data;
    long length;

    if (!file || fseek(file, 0, SEEK_END) || (length = ftell(file)) < 0 || fseek(file, 0, SEEK_SET)) {
        fprintf(stderr, "cannot read %s\n", path);
        exit(2);
    }
    data = malloc((size_t)length + 1);
    if (!data || fread(data, 1, (size_t)length, file) != (size_t)length) {
        fprintf(stderr, "cannot read %s\n", path);
        exit(2);
    }
    fclose(file);
    *size = (unsigned long)length;
    return data;
}

static void *work;

/* Unpacks one member into a new buffer of exactly its size. */
static unsigned char *unpack(const struct lha_entry *entry, long *result)
{
    unsigned char *out = malloc(entry->size ? entry->size : 1);

    *result = lha_extract(entry, out, entry->size, work, LHA_WORK_SIZE);
    return out;
}

/* The archive itself, or a member of it unpacked. */
static unsigned char *archive(const char *path, const char *member, unsigned long *size)
{
    unsigned char *data = load(path, size);
    struct lha lha;
    struct lha_entry entry;

    if (!member)
        return data;
    lha_open(&lha, data, *size);
    while (lha_next(&lha, &entry) == 1)
        if (!strcmp(entry.name, member)) {
            long length;
            unsigned char *out = unpack(&entry, &length);

            if (length < 0) {
                fprintf(stderr, "%s: error %ld\n", member, length);
                exit(1);
            }
            free(data);
            *size = (unsigned long)length;
            return out;
        }
    fprintf(stderr, "%s: no member %s\n", path, member);
    exit(1);
}

static double now(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void make_directories(char *path)
{
    for (char *p = path + 1; *p; ++p)
        if (*p == '/') {
            *p = 0;
            if (mkdir(path, 0755) && errno != EEXIST) {
                perror(path);
                exit(2);
            }
            *p = '/';
        }
}

static int extract(const char *path, const char *outdir, const char *member)
{
    unsigned long size, members = 0, bytes = 0, counts[8] = { 0 };
    unsigned char *data = archive(path, member, &size);
    struct lha lha;
    struct lha_entry entry;
    double start = now(), unpacking = 0;
    int result, failures = 0;

    lha_open(&lha, data, size);
    while ((result = lha_next(&lha, &entry)) == 1) {
        char name[4096];
        unsigned long at = (unsigned long)snprintf(name, 2048, "%s/", outdir);
        double t = now();
        long length;
        unsigned char *out = unpack(&entry, &length);
        FILE *file;

        unpacking += now() - t;
        ++members;
        ++counts[entry.method[3] == '0' ? 0 : entry.method[3] == '5' ? 1 : entry.method[3] == 'd' ? 2 : 3];
        if (length < 0) {
            printf("FAIL %s (%s): error %ld\n", entry.name, entry.method, length);
            ++failures;
            free(out);
            continue;
        }
        bytes += (unsigned long)length;
        for (const unsigned char *c = (const unsigned char *)entry.name; *c && at < sizeof name - 3; ++c)
            if (*c < 0x80)
                name[at++] = (char)*c;
            else {
                name[at++] = (char)(0xc0 | *c >> 6);
                name[at++] = (char)(0x80 | (*c & 0x3f));
            }
        name[at] = 0;
        make_directories(name);
        /* Amiga LhA keeps an empty directory as its name and a "/". */
        if (entry.method[3] == 'd' || (at && name[at - 1] == '/' && !length)) {
            mkdir(name, 0755);
            free(out);
            continue;
        }
        file = fopen(name, "wb");
        if (!file || fwrite(out, 1, (size_t)length, file) != (size_t)length || fclose(file)) {
            perror(name);
            exit(2);
        }
        free(out);
    }
    if (result < 0) {
        printf("FAIL %s: header error %d at %lu\n", path, result, lha.position);
        ++failures;
    }
    printf("%s%s%s: %lu members (lh0 %lu, lh5 %lu, lhd %lu, other %lu), %lu bytes, %.3f s in all, %.3f s unpacking\n",
           path, member ? " : " : "", member ? member : "", members, counts[0], counts[1], counts[2], counts[3],
           bytes, now() - start, unpacking);
    free(data);
    return failures ? 1 : 0;
}

static int list(const char *path, const char *member)
{
    unsigned long size;
    unsigned char *data = archive(path, member, &size);
    struct lha lha;
    struct lha_entry entry;
    int result;

    lha_open(&lha, data, size);
    while ((result = lha_next(&lha, &entry)) == 1)
        printf("%d %s %8lu %8lu %s\n", entry.level, entry.method, entry.packed_size, entry.size, entry.name);
    if (result < 0)
        printf("header error %d at %lu\n", result, lha.position);
    free(data);
    return result < 0;
}

static void put16(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void put32(unsigned char *p, unsigned long v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}

/* Writes an extended header: its size field, then type and data. */
static unsigned long extended(unsigned char *at, unsigned int type, const void *bytes, unsigned long length)
{
    put16(at, 3 + length);
    at[2] = (unsigned char)type;
    memcpy(at + 3, bytes, length);
    return 3 + length;
}

/* Writes ENTRY again with a level 1 or level 2 header: the file name in
 * an extended header (level 2) or the base header (level 1), the directory
 * in one of 0xff separators, and an unknown header to be skipped. */
static unsigned long rewrite(unsigned char *out, const struct lha_entry *entry, int level)
{
    const char *slash = strrchr(entry->name, '/');
    const char *file = slash ? slash + 1 : entry->name;
    unsigned long dir_length = slash ? (unsigned long)(slash - entry->name) : 0, file_length = strlen(file), at;
    unsigned char dir[512], unknown[5] = { 1, 2, 3, 4, 5 };

    for (unsigned long i = 0; i < dir_length; ++i)
        dir[i] = entry->name[i] == '/' ? 0xff : (unsigned char)entry->name[i];
    memcpy(out + 2, entry->method, 5);
    put32(out + 11, entry->size);
    put32(out + 15, 0x5c2d1234);
    out[19] = 0x20;
    out[20] = (unsigned char)level;
    if (level == 1) {
        unsigned long base = 27 + file_length, sum = 0, ext = 0;

        out[0] = (unsigned char)(base - 2);
        out[21] = (unsigned char)file_length;
        memcpy(out + 22, file, file_length);
        put16(out + 22 + file_length, entry->crc16);
        out[24 + file_length] = 'A';
        at = base - 2;
        if (dir_length)
            ext += extended(out + at + ext, 0x02, dir, dir_length);
        ext += extended(out + at + ext, 0x54, unknown, 5);
        put16(out + at + ext, 0);
        put32(out + 7, entry->packed_size + ext);
        for (unsigned long i = 2; i < base; ++i)
            sum += out[i];
        out[1] = (unsigned char)sum;
        at += ext + 2;
    } else {
        unsigned char crc[2] = { 0, 0 };

        put32(out + 7, entry->packed_size);
        put16(out + 21, entry->crc16);
        out[23] = 'A';
        at = 24;
        at += extended(out + at, 0x00, crc, 2);
        at += extended(out + at, 0x01, file, file_length);
        if (dir_length)
            at += extended(out + at, 0x02, dir, dir_length);
        at += extended(out + at, 0x54, unknown, 5);
        put16(out + at, 0);
        at += 2;
        put16(out, at);
    }
    memcpy(out + at, entry->packed, entry->packed_size);
    return at + entry->packed_size;
}

static int levels(const char *path, const char *member)
{
    unsigned long size;
    unsigned char *data = archive(path, member, &size);
    int failures = 0;

    for (int level = 1; level <= 2; ++level) {
        unsigned char *copy = malloc(size * 2 + 65536);
        unsigned long used = 0, count = 0;
        struct lha lha, again;
        struct lha_entry entry, other;

        lha_open(&lha, data, size);
        while (lha_next(&lha, &entry) == 1)
            used += rewrite(copy + used, &entry, level);
        copy[used++] = 0;
        lha_open(&lha, data, size);
        lha_open(&again, copy, used);
        while (lha_next(&lha, &entry) == 1) {
            long a, b;
            unsigned char *one, *two;

            if (lha_next(&again, &other) != 1 || strcmp(entry.name, other.name) || other.level != level ||
                other.size != entry.size || other.packed_size != entry.packed_size || !other.has_crc) {
                printf("FAIL level %d: %s read back as %s\n", level, entry.name, other.name);
                ++failures;
                break;
            }
            one = unpack(&entry, &a);
            two = unpack(&other, &b);
            if (a < 0 || a != b || memcmp(one, two, (size_t)a)) {
                printf("FAIL level %d: %s unpacks differently\n", level, entry.name);
                ++failures;
            }
            free(one);
            free(two);
            ++count;
        }
        if (lha_next(&again, &other) != 0) {
            printf("FAIL level %d: no end\n", level);
            ++failures;
        }
        printf("level %d: %lu members rewritten and unpacked\n", level, count);
        free(copy);
    }
    free(data);
    return failures ? 1 : 0;
}

static unsigned long long seed;

static unsigned long random_number(unsigned long below)
{
    seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
    return below ? (unsigned long)(seed >> 33) % below : 0;
}

static int fuzz(const char *path, unsigned long count, unsigned long long start, const char *member)
{
    unsigned long original_size, size = 0, entries = 0, unpacked = 0, crc_errors = 0, at = 0, i = 0;
    unsigned char *original = archive(path, member, &original_size), *data = malloc(original_size * 2 + 65536);
    struct lha lha;
    struct lha_entry entry;

    /* Headers of all three levels, in turn. */
    lha_open(&lha, original, original_size);
    while (lha_next(&lha, &entry) == 1) {
        if (i++ % 3 == 0) {
            memcpy(data + size, original + at, lha.position - at);
            size += lha.position - at;
        } else
            size += rewrite(data + size, &entry, (int)(i % 3) == 2 ? 1 : 2);
        at = lha.position;
    }
    data[size++] = 0;
    free(original);
    seed = start;
    for (unsigned long i = 0; i < count; ++i) {
        unsigned long length = size, kind = random_number(4);
        unsigned char *copy;
        struct lha lha;
        struct lha_entry entry;

        if (kind == 0)
            length = random_number(size + 1);
        copy = malloc(length ? length : 1);
        memcpy(copy, data, length);
        if (kind >= 1) {
            unsigned long flips = 1 + random_number(kind == 3 ? 200 : 8);

            for (unsigned long k = 0; k < flips && length; ++k) {
                unsigned long at = random_number(length);

                /* Mostly near headers and block starts: the first bytes. */
                if (kind == 2)
                    at = random_number(length < 4096 ? length : 4096);
                copy[at] = (unsigned char)random_number(256);
            }
        }
        /* Noise, or a member's packed data damaged, for each method. */
        for (int method = 0; method < 3; ++method) {
            struct lha_entry noise;
            unsigned long packed = random_number(4096);
            unsigned char *bytes = malloc(packed + 1), *out;
            long result;

            memset(&noise, 0, sizeof noise);
            memcpy(noise.method, method == 0 ? "-lh5-" : method == 1 ? "-lh6-" : "-lh7-", 6);
            for (unsigned long k = 0; k < packed; ++k)
                bytes[k] = (unsigned char)random_number(256);
            if (method == 0 && kind == 1 && size > packed + 64) {
                memcpy(bytes, data + 64, packed); /* within the first member */
                if (packed)
                    bytes[random_number(packed)] ^= 1;
            }
            noise.packed = bytes;
            noise.packed_size = packed;
            noise.size = random_number(200000);
            noise.has_crc = (int)random_number(2);
            out = malloc(noise.size + 1);
            result = lha_extract(&noise, out, noise.size, work, LHA_WORK_SIZE);
            if (result >= 0)
                ++unpacked;
            free(out);
            free(bytes);
        }
        lha_open(&lha, copy, length);
        for (int n = 0; n < 100000 && lha_next(&lha, &entry) == 1; ++n) {
            long result;
            unsigned char *out;

            ++entries;
            if (entry.size > 64UL * 1024 * 1024)
                continue;
            out = unpack(&entry, &result);
            if (result >= 0)
                ++unpacked;
            else if (result == LHA_ERROR_CRC)
                ++crc_errors;
            /* Also into a buffer that is too small. */
            if (entry.size > 1) {
                unsigned char *small = malloc(entry.size / 2);

                if (lha_extract(&entry, small, entry.size / 2, work, LHA_WORK_SIZE) >= 0 && entry.method[3] != 'd') {
                    printf("FAIL: unpacked into too small a buffer\n");
                    return 1;
                }
                free(small);
            }
            free(out);
        }
        free(copy);
    }
    printf("fuzz %s%s%s: %lu runs, %lu entries read, %lu unpacked whole, %lu CRC errors\n", path,
           member ? " : " : "", member ? member : "", count, entries, unpacked, crc_errors);
    free(data);
    return 0;
}

int main(int argc, char **argv)
{
    work = malloc(LHA_WORK_SIZE);
    if (argc >= 4 && !strcmp(argv[1], "extract"))
        return extract(argv[2], argv[3], argc > 4 ? argv[4] : NULL);
    if (argc >= 3 && !strcmp(argv[1], "list"))
        return list(argv[2], argc > 3 ? argv[3] : NULL);
    if (argc >= 3 && !strcmp(argv[1], "levels"))
        return levels(argv[2], argc > 3 ? argv[3] : NULL);
    if (argc >= 5 && !strcmp(argv[1], "fuzz"))
        return fuzz(argv[2], strtoul(argv[3], NULL, 0), strtoull(argv[4], NULL, 0), argc > 5 ? argv[5] : NULL);
    fprintf(stderr, "usage: see the top of test_lha.c\n");
    return 2;
}
