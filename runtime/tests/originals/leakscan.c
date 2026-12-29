// SPDX-License-Identifier: GPL-2.0-only
/* leakscan: does an image hold any piece of the original files?
 *
 *     leakscan [--report N] [--min BYTES] IMAGE... -- SOURCE...
 *
 * A prebuilt stick (mkusb.py --prebuilt) must have nothing of Amithlon or
 * AmigaOS in it. mkkit.py compares whole files by their digests; this looks
 * for pieces: every run of 96 bytes or more of a SOURCE (the CD image, the
 * update archive and its members unpacked, the payload, the setup files the
 * PC makes) that occurs anywhere in an IMAGE, at any byte offset.
 *
 * How: every 64-byte window of the sources that starts at a multiple of 32
 * goes into a table by a rolling hash; every window of the images, at every
 * offset, is looked up, and a hit is compared byte for byte. A run of at
 * least 64 + 31 bytes contains one window at a multiple of 32. Windows with
 * fewer than 12 different byte values (zeros, fill patterns, plain text
 * runs of few letters) are left out: they say nothing about where bytes come
 * from.
 *
 * Prints each run found once, with where it is in the image and in which
 * source, and exits with 1 if there was any of --min bytes or more (default
 * 96: all of them). Programs built with the same C library share its tables
 * with the originals (glibc's locale data: runs of up to 2 KB), and Amiga
 * programs share relocation tables of rising offsets; a file or a piece of
 * one is longer than that. tests/originals/prebuilt.sh uses --min 4096. Build: cc -O2 -o leakscan
 * leakscan.c. The sources are mapped, not read: they can be large.
 */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define WINDOW 64
#define STRIDE 32
#define DISTINCT 12
#define BASE 0x100000001b3ULL

struct file {
    const char *path;
    const unsigned char *data;
    size_t size;
};

struct slot {
    uint64_t hash;
    uint32_t file;
    uint64_t offset;
};

static struct file *sources;
static unsigned int source_count;
static struct slot *table;
static uint64_t table_mask;
static uint64_t power;          /* BASE ^ (WINDOW - 1) */

static int map_file(const char *path, struct file *file)
{
    int fd = open(path, O_RDONLY);
    struct stat status;

    if (fd < 0 || fstat(fd, &status) || !S_ISREG(status.st_mode)) {
        fprintf(stderr, "leakscan: cannot read %s\n", path);
        if (fd >= 0)
            close(fd);
        return 0;
    }
    file->path = path;
    file->size = (size_t)status.st_size;
    file->data = file->size ? mmap(0, file->size, PROT_READ, MAP_PRIVATE, fd, 0) : (const unsigned char *)"";
    close(fd);
    if (file->data == MAP_FAILED) {
        fprintf(stderr, "leakscan: cannot map %s\n", path);
        return 0;
    }
    madvise((void *)file->data, file->size, MADV_SEQUENTIAL);
    return 1;
}

static int informative(const unsigned char *window)
{
    unsigned char seen[256] = {0};
    int distinct = 0;

    for (int i = 0; i < WINDOW; ++i)
        if (!seen[window[i]]++ && ++distinct >= DISTINCT)
            return 1;
    return 0;
}

static uint64_t hash_window(const unsigned char *window)
{
    uint64_t h = 0;

    for (int i = 0; i < WINDOW; ++i)
        h = h * BASE + window[i];
    return h;
}

static void insert(uint64_t hash, uint32_t file, uint64_t offset)
{
    uint64_t at = (hash ^ hash >> 29) & table_mask;

    while (table[at].file) {
        if (table[at].hash == hash && !memcmp(sources[table[at].file - 1].data + table[at].offset,
                                               sources[file].data + offset, WINDOW))
            return;     /* the same bytes are there already */
        at = (at + 1) & table_mask;
    }
    table[at].hash = hash;
    table[at].file = file + 1;   /* 0 marks an empty slot */
    table[at].offset = offset;
}

static const struct slot *find(uint64_t hash, const unsigned char *window)
{
    uint64_t at = (hash ^ hash >> 29) & table_mask;

    for (; table[at].file; at = (at + 1) & table_mask)
        if (table[at].hash == hash &&
            !memcmp(sources[table[at].file - 1].data + table[at].offset, window, WINDOW))
            return &table[at];
    return 0;
}

int main(int argc, char **argv)
{
    unsigned int image_count = 0, report = 40, reported = 0;
    size_t least = 96;
    struct file *images;
    uint64_t windows = 0, slots, total_found = 0;
    int i, split = -1;

    for (i = 1; i < argc; ++i)
        if (!strcmp(argv[i], "--"))
            split = i;
    if (split < 0 || split == argc - 1) {
        fprintf(stderr, "usage: leakscan [--report N] [--min BYTES] IMAGE... -- SOURCE...\n");
        return 2;
    }
    images = calloc((size_t)argc, sizeof(*images));
    sources = calloc((size_t)argc, sizeof(*sources));
    for (i = 1; i < split; ++i) {
        if (!strcmp(argv[i], "--report") && i + 1 < split) {
            report = (unsigned int)atoi(argv[++i]);
            continue;
        }
        if (!strcmp(argv[i], "--min") && i + 1 < split) {
            least = (size_t)atol(argv[++i]);
            continue;
        }
        if (!map_file(argv[i], &images[image_count++]))
            return 2;
    }
    for (i = split + 1; i < argc; ++i)
        if (!map_file(argv[i], &sources[source_count++]))
            return 2;

    for (unsigned int f = 0; f < source_count; ++f)
        windows += sources[f].size / STRIDE + 1;
    for (slots = 1; slots < windows * 2; slots <<= 1)
        ;
    table = calloc(slots, sizeof(*table));
    if (!table) {
        fprintf(stderr, "leakscan: no memory for %llu slots\n", (unsigned long long)slots);
        return 2;
    }
    table_mask = slots - 1;
    for (unsigned int f = 0; f < source_count; ++f)
        for (size_t at = 0; at + WINDOW <= sources[f].size; at += STRIDE)
            if (informative(sources[f].data + at))
                insert(hash_window(sources[f].data + at), f, at);
    power = 1;
    for (int k = 0; k < WINDOW - 1; ++k)
        power *= BASE;

    for (unsigned int m = 0; m < image_count; ++m) {
        const struct file *image = &images[m];
        uint64_t h, run_end = 0, found = 0;

        if (image->size < WINDOW)
            continue;
        h = hash_window(image->data);
        for (size_t at = 0;; ++at) {
            if (at >= run_end) {
                const struct slot *slot = find(h, image->data + at);

                if (slot && informative(image->data + at)) {
                    /* Grow the match both ways to the whole run. */
                    const struct file *source = &sources[slot->file - 1];
                    size_t back = 0, forward = WINDOW;

                    while (back < at && back < slot->offset &&
                           image->data[at - back - 1] == source->data[slot->offset - back - 1])
                        ++back;
                    while (at + forward < image->size && slot->offset + forward < source->size &&
                           image->data[at + forward] == source->data[slot->offset + forward])
                        ++forward;
                    run_end = at + forward;
                    if (back + forward < least)
                        goto next;
                    ++found;
                    if (reported++ < report) {
                        printf("%s @ %zu: %zu bytes of %s @ %llu:", image->path, at - back, back + forward,
                               source->path, (unsigned long long)(slot->offset - back));
                        for (size_t k = 0; k < 48 && k < back + forward; ++k) {
                            unsigned char c = image->data[at - back + k];

                            putchar(c >= 32 && c < 127 ? c : '.');
                        }
                        putchar('\n');
                    }
                }
            }
        next:
            if (at + WINDOW >= image->size)
                break;
            h = (h - image->data[at] * power) * BASE + image->data[at + WINDOW];
        }
        printf("%s: %llu runs from the sources\n", image->path, (unsigned long long)found);
        total_found += found;
    }
    return total_found ? 1 : 0;
}
