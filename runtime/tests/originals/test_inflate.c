/* SPDX-License-Identifier: GPL-2.0-only */
/* Host test of userspace/originals/inflate.h.
 *
 *   test_inflate GZ EXPECTED     gunzips GZ and compares the result with the
 *                                file EXPECTED (unpacked by zlib); prints
 *                                whether the CRC matched and the time taken
 *   test_inflate -fuzz GZ N      N runs on truncated and damaged copies of
 *                                GZ; build with -fsanitize=address,undefined
 *   test_inflate -crc FILE       prints the CRC-32 of FILE in hex
 *   test_inflate -dump GZ        writes what gunzip makes of GZ (up to 64 MB) to
 *                                standard output and "RESULT CRC_OK" to
 *                                standard error, for differential.py
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../../userspace/originals/inflate.h"

static unsigned char *load(const char *path, unsigned long *length)
{
    FILE *file = fopen(path, "rb");
    unsigned char *data;
    long size;

    if (!file || fseek(file, 0, SEEK_END) || (size = ftell(file)) < 0) {
        perror(path);
        exit(2);
    }
    rewind(file);
    data = malloc((size_t)size + 1);
    if (!data || fread(data, 1, (size_t)size, file) != (size_t)size) {
        perror(path);
        exit(2);
    }
    fclose(file);
    *length = (unsigned long)size;
    return data;
}

static double now(void)
{
    struct timespec time;

    clock_gettime(CLOCK_MONOTONIC, &time);
    return (double)time.tv_sec + (double)time.tv_nsec / 1e9;
}

static int fuzz(const char *path, long runs)
{
    unsigned long length, capacity;
    unsigned char *original = load(path, &length);
    long size = gzip_size(original, length), counts[8] = {0};

    capacity = size > 0 ? (unsigned long)size : 1;
    srand(1);
    for (long run = 0; run < runs; ++run) {
        unsigned long used = length, room = capacity;
        unsigned char *copy, *out;
        int crc_ok, kind = rand() % 5;
        long result;

        if (kind == 0 && length)
            used = (unsigned long)rand() % length;       /* truncated */
        else if (kind == 3)
            room = (unsigned long)rand() % (capacity + 1); /* output too small */
        /* Exactly the size, so that the sanitizer sees any access past it. */
        copy = malloc(used ? used : 1);
        out = malloc(room ? room : 1);
        memcpy(copy, original, used);
        if (kind == 1 || kind == 2) {
            int flips = kind == 1 ? 1 : 1 + rand() % 20;

            for (int i = 0; i < flips && used; ++i) {
                /* Mostly near the start, where the code tables are. */
                unsigned long at = (unsigned long)rand() % (rand() % 2 && used > 512 ? 512 : used);

                copy[at] ^= (unsigned char)(1 + rand() % 255);
            }
        }
        if (kind == 4)                  /* a valid header, then noise */
            for (unsigned long i = 10; i < used; ++i)
                copy[i] = (unsigned char)rand();
        result = gunzip(copy, used, out, room, &crc_ok);
        ++counts[result >= 0 ? (crc_ok ? 6 : 7) : -result];
        free(copy);
        free(out);
    }
    printf("fuzz %s: %ld runs: ok %ld, ok with bad crc %ld, bad header %ld, corrupt %ld, "
           "no room %ld, truncated %ld\n", path, runs, counts[6], counts[7], counts[1], counts[2],
           counts[3], counts[4]);
    free(original);
    return 0;
}

int main(int argc, char **argv)
{
    unsigned long length, expected_length;
    unsigned char *in, *expected, *out;
    long size, result;
    int crc_ok;
    double start;

    if (argc == 4 && !strcmp(argv[1], "-fuzz"))
        return fuzz(argv[2], atol(argv[3]));
    if (argc == 3 && !strcmp(argv[1], "-crc")) {
        in = load(argv[2], &length);
        printf("%08x\n", crc32_update(crc32_update(0, in, length / 3), in + length / 3, length - length / 3));
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "-dump")) {
        in = load(argv[2], &length);
        out = malloc(64ul << 20);
        result = gunzip(in, length, out, 64ul << 20, &crc_ok);
        if (result > 0)
            fwrite(out, 1, (size_t)result, stdout);
        fprintf(stderr, "%ld %d\n", result, crc_ok);
        return 0;
    }
    if (argc != 3) {
        fprintf(stderr, "usage: test_inflate GZ EXPECTED | -fuzz GZ N | -crc FILE\n");
        return 2;
    }
    in = load(argv[1], &length);
    expected = load(argv[2], &expected_length);
    size = gzip_size(in, length);
    if (size < 0) {
        printf("FAIL %s: gzip_size %ld\n", argv[1], size);
        return 1;
    }
    if ((unsigned long)size != expected_length)
        printf("note %s: gzip_size %ld, expected %lu\n", argv[1], size, expected_length);
    out = malloc(expected_length + 1);
    start = now();
    result = gunzip(in, length, out, expected_length, &crc_ok);
    start = now() - start;
    if (result != (long)expected_length || memcmp(out, expected, expected_length)) {
        printf("FAIL %s: gunzip returned %ld, expected %lu bytes%s\n", argv[1], result, expected_length,
               result == (long)expected_length ? " (contents differ)" : "");
        return 1;
    }
    if (expected_length) {
        long small = gunzip(in, length, out, expected_length - 1, &crc_ok);
        int ignored;

        if (small != GUNZIP_NO_ROOM) {
            printf("FAIL %s: one byte short of room gave %ld\n", argv[1], small);
            return 1;
        }
        (void)gunzip(in, length, out, expected_length, &ignored);
        crc_ok = ignored;
    }
    if (length > 8 && gunzip(in, length - 1, out, expected_length, &crc_ok) != GUNZIP_TRUNCATED) {
        printf("FAIL %s: input one byte short was not refused\n", argv[1]);
        return 1;
    }
    (void)gunzip(in, length, out, expected_length, &crc_ok);
    printf("ok %s: %lu -> %lu bytes, crc %s, %.3f s (%.0f MB/s)\n", argv[1], length, expected_length,
           crc_ok ? "matches" : "DOES NOT MATCH", start, start > 0 ? (double)expected_length / start / 1e6 : 0);
    return 0;
}
