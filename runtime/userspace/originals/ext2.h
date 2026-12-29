/* SPDX-License-Identifier: GPL-2.0-only */
/* Reads files out of an ext2 file system image held in memory: the initial
 * RAM disk of the Amithlon CD (bigird, once unpacked by inflate.h), from
 * which the files of the original are taken. Only what such an image of
 * about 2001 uses is understood: blocks of 1, 2 or 4 KB (or larger), and
 * files mapped by direct, single, double and triple indirect blocks.
 * Directories are searched entry by entry, which works on indexed (htree)
 * directories as well. Files mapped by extents or held inline in the inode
 * are refused.
 *
 * The image comes from a file the user gives, so it may be anything:
 * every read from it is checked against its size first, and nothing in it
 * is trusted to be consistent.
 */
#ifndef AMITHLON_ORIGINALS_EXT2_H
#define AMITHLON_ORIGINALS_EXT2_H

#include <stddef.h>
#include <stdint.h>

/* Provided by the program (sys.h); the names are in brackets so that a
 * libc's string.h, which may define them as macros, can come first. */
void *(memcpy)(void *to, const void *from, size_t bytes);
void *(memset)(void *to, int value, size_t bytes);

#define EXT2_BAD_IMAGE -1       /* not ext2, or something in it is out of place */
#define EXT2_NOT_FOUND -2       /* no such name in the directory */
#define EXT2_WRONG_TYPE -3      /* a directory was wanted, or a regular file */
#define EXT2_UNSUPPORTED -4     /* extents, inline data, or too large */
#define EXT2_NO_ROOM -5         /* the file is larger than the buffer for it */

#define EXT2_ROOT_INODE 2
#define EXT2_EXTENTS_FLAG 0x80000u
#define EXT2_INLINE_DATA_FLAG 0x10000000u

/* What is known of an image once its superblock has been read. */
struct ext2_image {
    const unsigned char *data;
    uint64_t size;
    uint32_t block_size;
    uint32_t blocks_count;
    uint32_t first_data_block;
    uint32_t inodes_count;
    uint32_t inodes_per_group;
    uint32_t group_count;
    uint32_t inode_size;
    uint32_t descriptor_size;
    uint32_t revision;
};

struct ext2_inode {
    uint32_t mode;
    uint32_t flags;
    uint64_t size;
    uint32_t block[15];
};

static inline uint32_t ext2_le16(const unsigned char *at)
{
    return (uint32_t)at[0] | (uint32_t)at[1] << 8;
}

static inline uint32_t ext2_le32(const unsigned char *at)
{
    return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

/* Whether LENGTH bytes at OFFSET are inside the image. */
static inline int ext2_inside(const struct ext2_image *image, uint64_t offset, uint64_t length)
{
    return offset <= image->size && length <= image->size - offset;
}

static inline long ext2_open(struct ext2_image *image, const unsigned char *data, unsigned long size)
{
    const unsigned char *super = data + 1024;
    uint32_t log_block_size, blocks_per_group;

    image->data = data;
    image->size = size;
    if (!ext2_inside(image, 1024, 1024) || ext2_le16(super + 56) != 0xef53)
        return EXT2_BAD_IMAGE;
    log_block_size = ext2_le32(super + 24);
    if (log_block_size > 6)
        return EXT2_BAD_IMAGE;
    image->block_size = 1024u << log_block_size;
    image->inodes_count = ext2_le32(super + 0);
    image->blocks_count = ext2_le32(super + 4);
    image->first_data_block = ext2_le32(super + 20);
    blocks_per_group = ext2_le32(super + 32);
    image->inodes_per_group = ext2_le32(super + 40);
    image->revision = ext2_le32(super + 76);
    image->inode_size = image->revision ? ext2_le16(super + 88) : 128;
    image->descriptor_size = 32;
    if (image->revision && (ext2_le32(super + 96) & 0x80)) /* INCOMPAT_64BIT */
        image->descriptor_size = ext2_le16(super + 254);
    if (!blocks_per_group || !image->inodes_per_group || image->first_data_block >= image->blocks_count ||
        image->inode_size < 128 || image->inode_size > image->block_size ||
        (image->inode_size & (image->inode_size - 1)) || image->descriptor_size < 32 ||
        image->descriptor_size > image->block_size)
        return EXT2_BAD_IMAGE;
    image->group_count = (image->blocks_count - image->first_data_block - 1) / blocks_per_group + 1;
    return 0;
}

/* The place in the image of block NUMBER, or 0 if it is not in the image
 * (block 0 is never a block of a file: it holds the boot block and, for 1 KB
 * blocks, nothing of a file either).
 */
static inline const unsigned char *ext2_block(const struct ext2_image *image, uint32_t number)
{
    uint64_t offset = (uint64_t)number * image->block_size;

    if (!number || number >= image->blocks_count || !ext2_inside(image, offset, image->block_size))
        return 0;
    return image->data + offset;
}

static inline long ext2_inode_read(const struct ext2_image *image, uint32_t number, struct ext2_inode *inode)
{
    const unsigned char *descriptor, *raw;
    uint32_t group, index, table, i;
    uint64_t offset;

    if (!number || number > image->inodes_count)
        return EXT2_BAD_IMAGE;
    group = (number - 1) / image->inodes_per_group;
    index = (number - 1) % image->inodes_per_group;
    if (group >= image->group_count)
        return EXT2_BAD_IMAGE;
    offset = ((uint64_t)image->first_data_block + 1) * image->block_size + (uint64_t)group * image->descriptor_size;
    if (!ext2_inside(image, offset, 32))
        return EXT2_BAD_IMAGE;
    descriptor = image->data + offset;
    table = ext2_le32(descriptor + 8);
    offset = (uint64_t)table * image->block_size + (uint64_t)index * image->inode_size;
    if (!table || !ext2_inside(image, offset, 128))
        return EXT2_BAD_IMAGE;
    raw = image->data + offset;
    inode->mode = ext2_le16(raw + 0);
    inode->flags = ext2_le32(raw + 32);
    inode->size = ext2_le32(raw + 4);
    /* For a regular file of revision 1, the high half of the size is kept
     * where a directory's ACL would be. */
    if (image->revision && (inode->mode & 0xf000) == 0x8000)
        inode->size |= (uint64_t)ext2_le32(raw + 108) << 32;
    for (i = 0; i < 15; ++i)
        inode->block[i] = ext2_le32(raw + 40 + 4 * i);
    return 0;
}

/* The block of the image that holds block LOGICAL of a file: 0 for a hole,
 * or -1 if a block of indirect block numbers is not in the image.
 */
static inline int64_t ext2_map(const struct ext2_image *image, const struct ext2_inode *inode, uint64_t logical)
{
    uint64_t per_block = image->block_size / 4, span = 1;
    uint32_t number;
    unsigned int level;

    if (logical < 12)
        return inode->block[logical];
    logical -= 12;
    for (level = 1; level <= 3; ++level) {
        span *= per_block;
        if (logical < span)
            break;
        logical -= span;
    }
    if (level > 3)
        return -1;
    number = inode->block[11 + level];
    while (level--) {
        const unsigned char *table;

        span /= per_block;
        if (!number)
            return 0;
        table = ext2_block(image, number);
        if (!table)
            return -1;
        number = ext2_le32(table + 4 * (logical / span));
        logical %= span;
    }
    return number;
}

static inline long ext2_usable(const struct ext2_inode *inode)
{
    if (inode->flags & (EXT2_EXTENTS_FLAG | EXT2_INLINE_DATA_FLAG))
        return EXT2_UNSUPPORTED;
    if (inode->size > (uint64_t)(~0UL >> 1))
        return EXT2_UNSUPPORTED;
    return 0;
}

/* Looks for NAME (LENGTH bytes) in the directory of inode DIRECTORY. */
static inline long ext2_find(const struct ext2_image *image, uint32_t directory, const char *name,
                             unsigned long length, uint32_t *found)
{
    struct ext2_inode inode;
    uint64_t logical, data_blocks;
    long result;

    if ((result = ext2_inode_read(image, directory, &inode)) < 0)
        return result;
    if ((inode.mode & 0xf000) != 0x4000)
        return EXT2_WRONG_TYPE;
    if ((result = ext2_usable(&inode)) < 0)
        return result;
    data_blocks = (inode.size + image->block_size - 1) / image->block_size;
    for (logical = 0; logical < data_blocks; ++logical) {
        int64_t number = ext2_map(image, &inode, logical);
        const unsigned char *block;
        uint32_t at = 0;

        if (number < 0)
            return EXT2_BAD_IMAGE;
        if (!number)
            continue;
        block = ext2_block(image, (uint32_t)number);
        if (!block)
            return EXT2_BAD_IMAGE;
        while (at + 8 <= image->block_size) {
            uint32_t entry_inode = ext2_le32(block + at), record = ext2_le16(block + at + 4);
            uint32_t name_length = block[at + 6];
            unsigned long i;

            if (record < 8 || record > image->block_size - at || name_length + 8 > record)
                return EXT2_BAD_IMAGE;
            if (entry_inode && name_length == length) {
                for (i = 0; i < length && block[at + 8 + i] == (unsigned char)name[i]; ++i) {
                }
                if (i == length) {
                    *found = entry_inode;
                    return 0;
                }
            }
            at += record;
        }
    }
    return EXT2_NOT_FOUND;
}

/* Finds the inode of the file at PATH, which starts with a slash; empty
 * names (two slashes in a row, a slash at the end) are passed over.
 * Returns 0, or a negative EXT2_ error (and *inode_number is 0).
 */
static inline long ext2_lookup(const unsigned char *data, unsigned long size, const char *path,
                               unsigned long *inode_number)
{
    struct ext2_image image;
    uint32_t inode = EXT2_ROOT_INODE;
    long result;

    *inode_number = 0;
    if ((result = ext2_open(&image, data, size)) < 0)
        return result;
    if (*path != '/')
        return EXT2_NOT_FOUND;
    for (;;) {
        unsigned long length = 0;

        while (*path == '/') ++path;
        if (!*path)
            break;
        while (path[length] && path[length] != '/') ++length;
        if (length > 255)
            return EXT2_NOT_FOUND;
        if ((result = ext2_find(&image, inode, path, length, &inode)) < 0)
            return result;
        path += length;
    }
    *inode_number = inode;
    return 0;
}

/* The size of the file of inode INODE_NUMBER, or a negative EXT2_ error. */
static inline long ext2_file_size(const unsigned char *data, unsigned long size, unsigned long inode_number)
{
    struct ext2_image image;
    struct ext2_inode inode;
    long result;

    if ((result = ext2_open(&image, data, size)) < 0)
        return result;
    if (inode_number > 0xffffffffUL)
        return EXT2_BAD_IMAGE;
    if ((result = ext2_inode_read(&image, (uint32_t)inode_number, &inode)) < 0)
        return result;
    if (inode.size > (uint64_t)(~0UL >> 1))
        return EXT2_UNSUPPORTED;
    return (long)inode.size;
}

/* Copies the regular file of inode INODE_NUMBER into OUT; holes in it are
 * read as zeros. Returns its length, or a negative EXT2_ error.
 */
static inline long ext2_read(const unsigned char *data, unsigned long size, unsigned long inode_number,
                             unsigned char *out, unsigned long capacity)
{
    struct ext2_image image;
    struct ext2_inode inode;
    uint64_t logical, done;
    long result;

    if ((result = ext2_open(&image, data, size)) < 0)
        return result;
    if (inode_number > 0xffffffffUL)
        return EXT2_BAD_IMAGE;
    if ((result = ext2_inode_read(&image, (uint32_t)inode_number, &inode)) < 0)
        return result;
    if ((inode.mode & 0xf000) != 0x8000)
        return EXT2_WRONG_TYPE;
    if ((result = ext2_usable(&inode)) < 0)
        return result;
    if (inode.size > capacity)
        return EXT2_NO_ROOM;
    for (logical = 0, done = 0; done < inode.size; ++logical) {
        uint64_t piece = inode.size - done;
        int64_t number = ext2_map(&image, &inode, logical);

        if (piece > image.block_size)
            piece = image.block_size;
        if (number < 0)
            return EXT2_BAD_IMAGE;
        if (!number) {
            memset(out + done, 0, (size_t)piece);
        } else {
            const unsigned char *block = ext2_block(&image, (uint32_t)number);

            if (!block)
                return EXT2_BAD_IMAGE;
            memcpy(out + done, block, (size_t)piece);
        }
        done += piece;
    }
    return (long)inode.size;
}

#endif
