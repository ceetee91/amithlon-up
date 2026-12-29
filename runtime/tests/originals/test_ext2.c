/* SPDX-License-Identifier: GPL-2.0-only */
/* Host test of userspace/originals/ext2.h.
 *
 *   test_ext2 IMAGE PATH...      for each PATH, prints "DIGEST SIZE PATH" (the
 *                                sha256 of the file as read by ext2.h), or
 *                                "error N PATH"
 *   test_ext2 -cat IMAGE PATH    writes the file to standard output
 *   test_ext2 -fuzz IMAGE N PATH...
 *                                N runs on truncated and damaged copies of
 *                                IMAGE, reading every PATH; build with
 *                                -fsanitize=address,undefined
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../userspace/originals/sha256.h"
#include "../../userspace/originals/ext2.h"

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

static long largest = 1L << 30;   /* bytes; smaller while fuzzing, where sizes are garbage */

/* Reads PATH; returns its length or a negative error, and *data (malloc'd). */
static long read_path(const unsigned char *image, unsigned long size, const char *path, unsigned char **data)
{
    unsigned long inode;
    long result = ext2_lookup(image, size, path, &inode), length, got;

    *data = 0;
    if (result < 0)
        return result;
    length = ext2_file_size(image, size, inode);
    if (length < 0)
        return length;
    if (length > largest)
        length = largest;
    *data = malloc(length ? (size_t)length : 1);
    got = ext2_read(image, size, inode, *data, (unsigned long)length);
    if (got >= 0 && length && ext2_read(image, size, inode, *data, (unsigned long)length - 1) != EXT2_NO_ROOM)
        return -100;
    return got;
}

int main(int argc, char **argv)
{
    unsigned long size;
    unsigned char *image, *data;

    if (argc == 4 && !strcmp(argv[1], "-cat")) {
        long length;

        image = load(argv[2], &size);
        length = read_path(image, size, argv[3], &data);
        if (length < 0) {
            fprintf(stderr, "%s: error %ld\n", argv[3], length);
            return 1;
        }
        fwrite(data, 1, (size_t)length, stdout);
        return 0;
    }
    if (argc >= 5 && !strcmp(argv[1], "-fuzz")) {
        long runs = atol(argv[3]), ok = 0, failed = 0;

        /* Half of the damage goes to the first 300 KB, which hold the
         * superblock, group descriptors, bitmaps, inode tables and the root
         * directory; the rest anywhere. */
        image = load(argv[2], &size);
        largest = 64L << 20;
        srand(1);
        for (long run = 0; run < runs; ++run) {
            unsigned long used = size;
            unsigned char *copy;
            int kind = rand() % 3;

            if (kind == 0)
                used = (unsigned long)rand() % size;
            copy = malloc(used ? used : 1);
            memcpy(copy, image, used);
            if (kind) {
                int flips = 1 + rand() % (kind == 1 ? 4 : 64);

                for (int i = 0; i < flips; ++i) {
                    unsigned long limit = rand() % 2 ? (used < 300000 ? used : 300000) : used;
                    unsigned long at = ((unsigned long)rand() << 16 ^ (unsigned long)rand()) % limit;

                    if (rand() % 2 || at + 4 > used)
                        copy[at] ^= (unsigned char)(1 + rand() % 255);
                    else
                        memset(copy + at, rand() % 2 ? 0xff : rand() % 256, 4);
                }
            }
            for (int p = 4; p < argc; ++p) {
                long length = read_path(copy, used, argv[p], &data);

                if (length >= 0)
                    ++ok;
                else
                    ++failed;
                free(data);
            }
            free(copy);
        }
        printf("fuzz %s: %ld runs: %ld reads succeeded, %ld refused\n", argv[2], runs, ok, failed);
        return 0;
    }
    if (argc < 3) {
        fprintf(stderr, "usage: test_ext2 IMAGE PATH... | -cat IMAGE PATH | -fuzz IMAGE N PATH...\n");
        return 2;
    }
    image = load(argv[1], &size);
    for (int p = 2; p < argc; ++p) {
        long length = read_path(image, size, argv[p], &data);

        if (length < 0) {
            printf("error %ld %s\n", length, argv[p]);
        } else {
            struct sha256_state state;
            unsigned char digest[32];
            char text[65];

            sha256_init(&state);
            sha256_update(&state, data, (unsigned long)length);
            sha256_final(&state, digest);
            sha256_hex(digest, text);
            printf("%s %ld %s\n", text, length, argv[p]);
        }
        free(data);
    }
    return 0;
}
