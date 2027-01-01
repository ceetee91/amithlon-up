/* SPDX-License-Identifier: GPL-2.0-only
 * Pictures of the screen as PNG files, for the Print Screen key.
 *
 * The presenter (presenter.h) takes the copies of the pixels; this file
 * turns one copy into a PNG file and finds the place and the name for it.
 * No library is used, so everything a PNG needs is here:
 *
 *   - the file is the 8-byte signature and three kinds of "chunk": IHDR
 *     (size, and that the pixels are 8-bit red, green, blue), IDAT (the
 *     compressed pixels, in as many chunks as it takes) and IEND. Every
 *     chunk ends with a CRC-32 of its type and contents;
 *   - the pixels are rows, each with a byte in front that says how it is
 *     "filtered"; 0 here, the row as it is. The rows are compressed as a
 *     zlib stream: two bytes of header, deflate data, and an Adler-32 sum of
 *     the uncompressed bytes at the end;
 *   - the deflate data is one block with the fixed codes of the deflate
 *     standard (RFC 1951, 3.2.6), so no code tables have to be built or
 *     stored. A byte is a literal unless the bytes from it on repeat what
 *     came 3 bytes before (the pixel to the left: a run of one colour) or
 *     one row before (the same as the row above). Then it is a "match" of
 *     up to 258 bytes. Screens of AmigaOS are mostly flat colour, which
 *     this makes small: a Workbench of 1920x1080 is about 100 kB instead
 *     of 6 MB. A picture where nothing repeats grows by an eighth at most.
 *
 * Nothing here is clever, on purpose: the pictures are for finding faults,
 * and must show exactly the pixels that were copied.
 */

#define PICTURE_CHUNK 262144U       /* the most data in one IDAT chunk */

/* The pixels of one picture, as they were copied: 8 bits through a table
 * of colours (0x00RRGGBB), 16 bits RGB565, or 32 bits XRGB8888, all
 * little-endian, as the emulator and the graphics device have them. */
struct picture_pixels {
    const __u8 *rows;
    __u32 width, height, stride, bpp;
    const __u32 *colours;
    __u32 format;               /* AMITHLON_FORMAT_*: 15 bits, and the Amiga's byte order; 0 the above */
};

static __u32 crc_table[256];

static void crc_start(void)
{
    for (__u32 n = 0; n < 256; ++n) {
        __u32 c = n;

        for (int k = 0; k < 8; ++k)
            c = c & 1 ? 0xedb88320U ^ (c >> 1) : c >> 1;
        crc_table[n] = c;
    }
}

/* The CRC-32 of PNG (and zip): start with 0xffffffff, end inverted. */
static __u32 crc_add(__u32 crc, const __u8 *bytes, __u32 count)
{
    while (count--)
        crc = crc_table[(crc ^ *bytes++) & 0xff] ^ (crc >> 8);
    return crc;
}

static void put_be32(__u8 *at, __u32 value)
{
    at[0] = (__u8)(value >> 24);
    at[1] = (__u8)(value >> 16);
    at[2] = (__u8)(value >> 8);
    at[3] = (__u8)value;
}

/* The file being written, and the deflate data being collected for the
 * next IDAT chunk. "data" has room for the chunk's length and type in
 * front and for its CRC behind. */
struct png_out {
    long fd;
    long error;                 /* the first failure: a negative errno value */
    __u64 written;
    __u8 *data;
    __u32 used;
    __u64 bits;                 /* not yet whole bytes, the first one lowest */
    unsigned int count;
    __u32 adler_low, adler_high;
};

static void png_write_all(struct png_out *out, const __u8 *bytes, __u32 count)
{
    while (count && !out->error) {
        long done = sys(__NR_write, out->fd, bytes, count);

        if (done == -EINTR)
            continue;
        if (done <= 0) {
            out->error = done < 0 ? done : -EIO;
            return;
        }
        bytes += done;
        count -= (__u32)done;
        out->written += (__u64)done;
    }
}

/* Writes a chunk whose contents are already at data + 8. */
static void png_chunk(struct png_out *out, __u8 *data, const char *type, __u32 length)
{
    __u32 crc;

    put_be32(data, length);
    memcpy(data + 4, type, 4);
    crc = crc_add(0xffffffffU, data + 4, length + 4) ^ 0xffffffffU;
    put_be32(data + 8 + length, crc);
    png_write_all(out, data, length + 12);
}

static void deflate_byte(struct png_out *out, __u8 byte)
{
    out->data[8 + out->used++] = byte;
    if (out->used == PICTURE_CHUNK) {
        png_chunk(out, out->data, "IDAT", out->used);
        out->used = 0;
    }
}

/* Bits go into the stream lowest first (RFC 1951, 3.1.1). */
static void deflate_bits(struct png_out *out, __u32 value, unsigned int count)
{
    out->bits |= (__u64)value << out->count;
    out->count += count;
    while (out->count >= 8) {
        deflate_byte(out, (__u8)out->bits);
        out->bits >>= 8;
        out->count -= 8;
    }
}

/* A Huffman code goes in with its first bit, the highest, first. */
static void deflate_code(struct png_out *out, __u32 code, unsigned int length)
{
    __u32 reversed = 0;

    for (unsigned int i = 0; i < length; ++i)
        reversed |= ((code >> i) & 1) << (length - 1 - i);
    deflate_bits(out, reversed, length);
}

/* The fixed code of a literal byte (0-255), the end of the block (256) or
 * a length code (257-285). */
static void deflate_symbol(struct png_out *out, __u32 symbol)
{
    if (symbol < 144)
        deflate_code(out, 0x30 + symbol, 8);
    else if (symbol < 256)
        deflate_code(out, 0x190 + symbol - 144, 9);
    else if (symbol < 280)
        deflate_code(out, symbol - 256, 7);
    else
        deflate_code(out, 0xc0 + symbol - 280, 8);
}

/* A match: "length" bytes (3 to 258) that repeat those "distance" bytes
 * before (1 to 32768). The tables of RFC 1951, 3.2.5. */
static void deflate_match(struct png_out *out, __u32 length, __u32 distance)
{
    static const __u16 length_base[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const __u8 length_extra[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const __u16 distance_base[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
        1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const __u8 distance_extra[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    unsigned int i = 28;

    while (length_base[i] > length)
        --i;
    deflate_symbol(out, 257 + i);
    deflate_bits(out, length - length_base[i], length_extra[i]);
    i = 29;
    while (distance_base[i] > distance)
        --i;
    deflate_code(out, i, 5);
    deflate_bits(out, distance - distance_base[i], distance_extra[i]);
}

/* Adds bytes to the Adler-32 sum of the uncompressed data. 5552 bytes is
 * the most that can be added before the sums must be reduced (zlib's NMAX). */
static void adler_add(struct png_out *out, const __u8 *bytes, __u32 count)
{
    while (count) {
        __u32 part = count < 5552 ? count : 5552;

        count -= part;
        while (part--) {
            out->adler_low += *bytes++;
            out->adler_high += out->adler_low;
        }
        out->adler_low %= 65521;
        out->adler_high %= 65521;
    }
}

/* How many bytes from row[at] on repeat those "distance" bytes before,
 * inside the row, at most 258. */
static __u32 match_length(const __u8 *row, const __u8 *before, __u32 at, __u32 end)
{
    __u32 length = 0, most = end - at < 258 ? end - at : 258;

    while (length < most && row[at + length] == before[at + length])
        ++length;
    return length;
}

/* One row of RGB bytes, with its filter byte, into the deflate data.
 * "above" is the row before, or null for the first row. "stride" is how
 * far apart the two are in the uncompressed data. */
static void deflate_row(struct png_out *out, const __u8 *row, const __u8 *above, __u32 bytes)
{
    static const __u8 no_filter = 0;
    __u32 stride = bytes + 1;

    deflate_symbol(out, no_filter);
    adler_add(out, &no_filter, 1);
    adler_add(out, row, bytes);
    for (__u32 at = 0; at < bytes;) {
        __u32 left = at >= 3 ? match_length(row, row - 3, at, bytes) : 0;
        __u32 up = above && stride <= 32768 ? match_length(row, above, at, bytes) : 0;

        if (up >= 3 && up >= left) {
            deflate_match(out, up, stride);
            at += up;
        } else if (left >= 3) {
            deflate_match(out, left, 3);
            at += left;
        } else {
            deflate_symbol(out, row[at++]);
        }
    }
}

/* Converts a row of copied pixels into RGB bytes. */
static void picture_row(const struct picture_pixels *pixels, __u32 y, __u8 *rgb)
{
    const __u8 *line = pixels->rows + (unsigned long)y * pixels->stride;

    for (__u32 x = 0; x < pixels->width; ++x, rgb += 3) {
        __u32 colour;

        if (pixels->bpp == 8) {
            colour = pixels->colours[line[x]];
        } else if (pixels->bpp == 16) {
            __u32 pixel = (__u32)line[2 * x] | (__u32)line[2 * x + 1] << 8;
            __u32 red, green, blue;

            if (pixels->format == AMITHLON_FORMAT_R5G6B5 || pixels->format == AMITHLON_FORMAT_R5G5B5)
                pixel = (pixel >> 8 | pixel << 8) & 0xffff;
            red = pixel >> 11;
            green = (pixel >> 5) & 63;
            blue = pixel & 31;
            if (pixels->format == AMITHLON_FORMAT_R5G5B5PC || pixels->format == AMITHLON_FORMAT_R5G5B5) {
                red = (pixel >> 10) & 31;
                green = (pixel >> 5) & 31;
                green = green << 1 | green >> 4;
            }

            /* 5 and 6 bits widened to 8 by repeating the top bits, as the
             * presenter does: full intensity stays full. */
            colour = (red << 3 | red >> 2) << 16 | (green << 2 | green >> 4) << 8 | (blue << 3 | blue >> 2);
        } else if (pixels->format == AMITHLON_FORMAT_A8R8G8B8) {
            colour = (__u32)line[4 * x + 1] << 16 | (__u32)line[4 * x + 2] << 8 | (__u32)line[4 * x + 3];
        } else {
            colour = (__u32)line[4 * x] | (__u32)line[4 * x + 1] << 8 | (__u32)line[4 * x + 2] << 16;
        }
        rgb[0] = (__u8)(colour >> 16);
        rgb[1] = (__u8)(colour >> 8);
        rgb[2] = (__u8)colour;
    }
}

/* Writes the picture as a PNG file to fd. "work" has room for two rows of
 * RGB and for one chunk. Returns 0 or a negative errno value; the size of
 * the file in "bytes". */
static long png_write(long fd, const struct picture_pixels *pixels, __u8 *work, __u64 *bytes)
{
    static const __u8 signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    struct png_out out = {0};
    __u32 row_bytes = pixels->width * 3;
    __u8 *rows[2] = {work, work + row_bytes}, header[8 + 13 + 4];

    out.fd = fd;
    out.data = work + 2 * (unsigned long)row_bytes;
    out.adler_low = 1;
    crc_start();
    png_write_all(&out, signature, sizeof(signature));
    put_be32(header + 8, pixels->width);
    put_be32(header + 12, pixels->height);
    header[16] = 8;                 /* bits per sample */
    header[17] = 2;                 /* red, green, blue */
    header[18] = header[19] = header[20] = 0;   /* deflate, filters per row, not interlaced */
    png_chunk(&out, header, "IHDR", 13);

    deflate_byte(&out, 0x78);       /* deflate with a window of 32 kB */
    deflate_byte(&out, 0x01);       /* no dictionary; 0x7801 is a multiple of 31 */
    deflate_bits(&out, 3, 3);       /* the last block, fixed codes */
    for (__u32 y = 0; y < pixels->height && !out.error; ++y) {
        picture_row(pixels, y, rows[y & 1]);
        deflate_row(&out, rows[y & 1], y ? rows[(y - 1) & 1] : 0, row_bytes);
    }
    deflate_symbol(&out, 256);      /* end of the block */
    if (out.count)
        deflate_bits(&out, 0, 8 - out.count);
    deflate_byte(&out, (__u8)(out.adler_high >> 8));
    deflate_byte(&out, (__u8)out.adler_high);
    deflate_byte(&out, (__u8)(out.adler_low >> 8));
    deflate_byte(&out, (__u8)out.adler_low);
    if (out.used)
        png_chunk(&out, out.data, "IDAT", out.used);
    png_chunk(&out, header, "IEND", 0);
    *bytes = out.written;
    return out.error;
}

/* --- where the pictures go ------------------------------------------------------ */

/* amithlon/pictures on the boot medium of a real machine; in the virtual
 * machine, which has no such medium, on the disk of shared files if
 * boot.py attached one (--shared). */
static const char *picture_directory(const char **name)
{
    struct stat node;

    if (sys(__NR_stat, "/medium/amithlon", &node) == 0) {
        *name = "amithlon/pictures";
        return "/medium/amithlon/pictures";
    }
    if (sys(__NR_stat, "/shared", &node) == 0) {
        *name = "pictures on the disk of shared files";
        return "/shared/pictures";
    }
    *name = "";
    return 0;
}

/* The number of the next picture: one more than the highest of the names
 * NNN-... in the directory. */
static unsigned long picture_number(const char *directory)
{
    struct entry {
        unsigned long long inode;
        long long offset;
        unsigned short length;
        unsigned char type;
        char name[];
    };
    static char entries[8192];
    unsigned long highest = 0;
    long fd = sys(__NR_open, directory, O_RDONLY | O_DIRECTORY), size;

    while (fd >= 0 && (size = sys(__NR_getdents64, fd, entries, sizeof(entries))) > 0) {
        for (long position = 0; position < size;) {
            const struct entry *entry = (const void *)(entries + position);
            const char *digit = entry->name;
            unsigned long number = 0;

            position += entry->length;
            if (*digit < '0' || *digit > '9')
                continue;
            while (*digit >= '0' && *digit <= '9')
                number = number * 10 + (unsigned long)(*digit++ - '0');
            if (*digit == '-' && number > highest)
                highest = number;
        }
    }
    if (fd >= 0)
        (void)sys(__NR_close, fd);
    return highest + 1;
}

/* "007" for 7: three digits at least, so that the names sort in order
 * (format() has no field widths). */
static void picture_digits(char *text, unsigned int size, unsigned long number)
{
    if (number < 1000)
        (void)format(text, size, "%lu%lu%lu", number / 100, number / 10 % 10, number % 10);
    else
        (void)format(text, size, "%lu", number);
}

/* Writes one picture as DIRECTORY/NAME: first under a temporary name, made
 * to reach the medium, then renamed, so that a file of that name is always
 * a whole picture, also if the machine goes off in between. Returns 0 or a
 * negative errno value; the size of the file in "bytes". */
static long picture_save(const char *directory, const char *name, const struct picture_pixels *pixels,
                         __u8 *work, __u64 *bytes)
{
    char path[160], temporary[160];
    long fd, result;

    (void)format(path, sizeof(path), "%s/%s", directory, name);
    (void)format(temporary, sizeof(temporary), "%s/%s.tmp", directory, name);
    *bytes = 0;
    fd = sys(__NR_open, temporary, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return fd;
    result = png_write(fd, pixels, work, bytes);
    if (!result)
        result = sys(__NR_fsync, fd);
    (void)sys(__NR_close, fd);
    if (!result)
        result = sys(__NR_rename, temporary, path);
    if (result)
        (void)sys(__NR_unlink, temporary);
    return result;
}

/* What a failure to write means, for the log. */
static const char *picture_failure(long error)
{
    return error == -ENOSPC ? ", the medium is full" : error == -EROFS ? ", the medium is read-only" : "";
}
