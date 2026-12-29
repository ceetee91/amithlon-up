/* SPDX-License-Identifier: GPL-2.0-only */
/* Is there an AmigaOS to start on this disk? Reads an Amiga partition table
 * (RDB) and looks on every bootable partition for S/Startup-Sequence, the
 * file AmigaOS runs when it starts. It only reads.
 *
 * It knows the Amiga's own file systems with names of up to 30 letters
 * (DOS\0 to DOS\5: FFS and OFS) and PFS3 (PFS\1 to PFS\3, PDS\3). Any other
 * partition counts as one it cannot tell about.
 *
 * Nothing of the operating system is used here but the reader the caller
 * passes, so that tests/amigadisk_test.c can run it on image files. Every
 * number that comes from the disk is checked before it is used, and every
 * chain is followed for a limited number of steps: the disk may hold
 * anything.
 */
#ifndef AMITHLON_AMIGADISK_H
#define AMITHLON_AMIGADISK_H

/* Reads `count` blocks of 512 bytes from block `block` of the disk; 0 if
 * all arrived. */
typedef int (*amiga_reader)(void *context, unsigned long block, unsigned int count, void *buffer);

enum { AMIGA_NONE, AMIGA_UNKNOWN, AMIGA_SYSTEM };

struct amiga_volume {
    amiga_reader read;
    void *context;
    unsigned long start, blocks;        /* the partition, in blocks of 512 bytes */
    unsigned int size;                  /* of the file system's own blocks, in units of 512 bytes */
};

#define AMIGA_BLOCK_MAX 8192

static inline unsigned long amiga_long(const unsigned char *data, unsigned int offset)
{
    return (unsigned long)data[offset] << 24 | (unsigned long)data[offset + 1] << 16 |
           (unsigned long)data[offset + 2] << 8 | data[offset + 3];
}

static inline unsigned int amiga_word(const unsigned char *data, unsigned int offset)
{
    return (unsigned int)data[offset] << 8 | data[offset + 1];
}

static inline int amiga_read(const struct amiga_volume *volume, unsigned long block, unsigned int count, void *buffer)
{
    if (block >= volume->blocks || count > volume->blocks - block)
        return -1;
    return volume->read(volume->context, volume->start + block, count, buffer);
}

static inline unsigned char amiga_upper(unsigned char letter)
{
    return letter >= 'a' && letter <= 'z' ? (unsigned char)(letter - 32) : letter;
}

/* A name on the disk, with its length in front, and one of ours. */
static inline int amiga_named(const unsigned char *found, const char *name)
{
    unsigned int length = 0;

    while (name[length]) {
        if (length >= found[0] || amiga_upper(found[1 + length]) != amiga_upper((unsigned char)name[length]))
            return 0;
        ++length;
    }
    return length == found[0];
}

/* --- FFS and OFS ------------------------------------------------------------------ */

/* The header block of `name` in the directory whose block is in "block",
 * which is replaced by it. 0 if it is not there. */
static inline int ffs_find(const struct amiga_volume *volume, unsigned char *block, const char *name)
{
    unsigned int bytes = volume->size * 512, slots = bytes / 4 - 56, hash = 0;
    unsigned long next;

    while (name[hash]) ++hash;
    for (const char *letter = name; *letter; ++letter)
        hash = (hash * 13 + amiga_upper((unsigned char)*letter)) & 0x7ff;
    next = amiga_long(block, 24 + 4 * (hash % slots));
    for (unsigned int steps = 0; next && steps < 1000; ++steps) {
        if (next >= volume->blocks / volume->size ||
            amiga_read(volume, next * volume->size, volume->size, block) || amiga_long(block, 0) != 2)
            return 0;
        if (amiga_named(block + bytes - 80, name))
            return 1;
        next = amiga_long(block, bytes - 16);
    }
    return 0;
}

static inline int ffs_system(const struct amiga_volume *volume, unsigned int reserved, unsigned char *block)
{
    unsigned long blocks = volume->blocks / volume->size, root = (blocks - 1 + reserved) / 2;
    unsigned int bytes = volume->size * 512;

    if (amiga_read(volume, root * volume->size, volume->size, block) ||
        amiga_long(block, 0) != 2 || amiga_long(block, bytes - 4) != 1)
        return AMIGA_NONE;              /* not formatted */
    return ffs_find(volume, block, "S") && amiga_long(block, bytes - 4) == 2 &&
           ffs_find(volume, block, "Startup-Sequence") ? AMIGA_SYSTEM : AMIGA_NONE;
}

/* --- PFS3 ------------------------------------------------------------------------- */

struct pfs {
    struct amiga_volume volume;         /* its "size" is that of PFS3's reserved blocks */
    unsigned long options, index[99], super[16];
    unsigned char block[AMIGA_BLOCK_MAX];
};

static inline int pfs_read(struct pfs *pfs, unsigned long block, unsigned int id)
{
    return block && !amiga_read(&pfs->volume, block, pfs->volume.size, pfs->block) &&
           amiga_word(pfs->block, 0) == id;
}

/* The anode of a number: how many blocks, from where, and the number of the
 * anode that goes on after them. */
static inline int pfs_anode(struct pfs *pfs, unsigned long number, unsigned long *blocks, unsigned long *start,
                            unsigned long *next)
{
    unsigned int bytes = pfs->volume.size * 512;
    unsigned long each = (bytes - 16) / 12, entries = (bytes - 12) / 4, sequence, offset, index, block;

    if (pfs->options & 2) {             /* MODE_SPLITTED_ANODES */
        sequence = number >> 16;
        offset = number & 0xffff;
    } else {
        sequence = number / each;
        offset = number % each;
    }
    if (offset >= each)
        return 0;
    index = sequence / entries;
    if (pfs->options & 128) {           /* MODE_SUPERINDEX */
        if (index / entries >= 16 || !pfs_read(pfs, pfs->super[index / entries], 0x5342 /* SB */))
            return 0;
        block = amiga_long(pfs->block, 12 + 4 * (unsigned int)(index % entries));
    } else {
        if (index >= 99)
            return 0;
        block = pfs->index[index];
    }
    if (!pfs_read(pfs, block, 0x4942 /* IB */))
        return 0;
    block = amiga_long(pfs->block, 12 + 4 * (unsigned int)(sequence % entries));
    if (!pfs_read(pfs, block, 0x4142 /* AB */))
        return 0;
    offset = 16 + 12 * offset;
    *blocks = amiga_long(pfs->block, (unsigned int)offset);
    *start = amiga_long(pfs->block, (unsigned int)offset + 4);
    *next = amiga_long(pfs->block, (unsigned int)offset + 8);
    return 1;
}

/* The anode of `name` in a directory; 0 if it is not there. */
static inline unsigned long pfs_find(struct pfs *pfs, unsigned long directory, const char *name, int *type)
{
    unsigned int bytes = pfs->volume.size * 512;

    for (unsigned int steps = 0; directory && steps < 1000; ++steps) {
        unsigned long blocks, start, next;

        if (!pfs_anode(pfs, directory, &blocks, &start, &next))
            return 0;
        /* A cluster of a directory is one reserved block. */
        if (!pfs_read(pfs, start, 0x4442 /* DB */))
            return 0;
        for (unsigned int at = 20; at + 20 < bytes && pfs->block[at]; at += pfs->block[at]) {
            if (at + 18u + pfs->block[at + 17] <= bytes && amiga_named(pfs->block + at + 17, name)) {
                *type = (signed char)pfs->block[at + 1];
                return amiga_long(pfs->block, at + 2);
            }
        }
        directory = next;
    }
    return 0;
}

static inline int pfs_system(const struct amiga_volume *partition, struct pfs *pfs)
{
    unsigned long found, extension;
    unsigned int size;
    int type = 0;

    pfs->volume = *partition;
    if (amiga_read(partition, 2, 1, pfs->block) || (amiga_long(pfs->block, 0) & ~3UL) != 0x50465300 /* PFS */)
        return AMIGA_NONE;              /* not formatted */
    pfs->options = amiga_long(pfs->block, 4);
    size = amiga_word(pfs->block, 64);
    if (size < 512 || size > AMIGA_BLOCK_MAX || size % 512)
        return AMIGA_UNKNOWN;
    extension = amiga_long(pfs->block, 88);
    for (unsigned int i = 0; i < 99; ++i)
        pfs->index[i] = amiga_long(pfs->block, 96 + 4 * (5 + i));
    pfs->volume.size = size / 512;
    if (pfs->options & 8192)            /* MODE_INDEXING: directories of another kind */
        return AMIGA_UNKNOWN;
    if (pfs->options & 128) {
        if (!pfs_read(pfs, extension, 0x4558 /* EX */))
            return AMIGA_UNKNOWN;
        for (unsigned int i = 0; i < 16; ++i)
            pfs->super[i] = amiga_long(pfs->block, 64 + 4 * i);
    }
    found = pfs_find(pfs, 5 /* the root directory */, "S", &type);
    if (!found || type != 2)
        return AMIGA_NONE;
    return pfs_find(pfs, found, "Startup-Sequence", &type) ? AMIGA_SYSTEM : AMIGA_NONE;
}

/* --- the disk --------------------------------------------------------------------- */

/* AMIGA_SYSTEM if a bootable partition has an AmigaOS on it; AMIGA_UNKNOWN
 * if none has, but one could not be told; otherwise AMIGA_NONE. "name" (32
 * bytes) receives the name of the partition that the answer is about. */
static inline int amiga_system(amiga_reader read, void *context, unsigned long disk_blocks, char *name)
{
    static struct pfs pfs;
    static unsigned char block[AMIGA_BLOCK_MAX];
    unsigned long next = 0xffffffff;
    int answer = AMIGA_NONE;

    name[0] = 0;
    for (unsigned long at = 0; at < 16 && next == 0xffffffff; ++at) {
        if (at >= disk_blocks || read(context, at, 1, block))
            return AMIGA_NONE;
        if (amiga_long(block, 0) == 0x5244534b /* RDSK */)
            next = amiga_long(block, 28);
    }
    for (unsigned int steps = 0; next != 0xffffffff && next < disk_blocks && steps < 64; ++steps) {
        struct amiga_volume volume = {read, context, 0, 0, 0};
        unsigned long cylinder, low, high, type;
        unsigned int reserved, flags, length;
        char found[32];
        int result;

        if (read(context, next, 1, block) || amiga_long(block, 0) != 0x50415254 /* PART */)
            break;
        next = amiga_long(block, 16);
        flags = (unsigned int)amiga_long(block, 20);
        length = block[36] < 31 ? block[36] : 31;
        for (unsigned int i = 0; i < length; ++i)
            found[i] = block[37 + i] >= ' ' && block[37 + i] < 127 ? (char)block[37 + i] : '?';
        found[length] = 0;
        /* The environment: long 1 is the block size in longs, 3 the heads,
         * 4 the sectors a block, 5 the blocks a track, 6 the reserved
         * blocks, 9 and 10 the cylinders, 16 the file system. */
        cylinder = amiga_long(block, 128 + 12) * amiga_long(block, 128 + 20);
        low = amiga_long(block, 128 + 36);
        high = amiga_long(block, 128 + 40);
        type = amiga_long(block, 128 + 64);
        reserved = (unsigned int)amiga_long(block, 128 + 24);
        volume.size = (unsigned int)amiga_long(block, 128 + 4) / 128 * (unsigned int)amiga_long(block, 128 + 16);
        if (!(flags & 1) || !cylinder || cylinder > 1UL << 24 || high < low ||
            volume.size < 1 || volume.size > AMIGA_BLOCK_MAX / 512)
            continue;
        volume.start = low * cylinder;
        volume.blocks = (high - low + 1) * cylinder;
        if (volume.start >= disk_blocks || volume.blocks > disk_blocks - volume.start)
            continue;
        if (type >> 8 == 0x444f53 && (type & 255) <= 5)
            result = ffs_system(&volume, reserved, block);
        else if (type >> 8 == 0x504653 || type == 0x50445303 /* PDS\3 */)
            result = pfs_system(&volume, &pfs);
        else
            result = AMIGA_UNKNOWN;
        if (result > answer) {
            answer = result;
            for (unsigned int i = 0; i < 32; ++i)
                name[i] = found[i];
        }
        if (answer == AMIGA_SYSTEM)
            break;
    }
    return answer;
}

#endif
