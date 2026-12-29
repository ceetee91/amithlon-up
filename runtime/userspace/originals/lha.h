/* SPDX-License-Identifier: GPL-2.0-only */
/* Reads LHA (.lha, .lzh) archives held in memory, as Amiga LhA makes them:
 * the Amithlon update archive and the AmigaOS 3.9 install archive, whose
 * files we install. Headers of levels 0, 1 and 2 are read, and the
 * methods -lh0- (stored), -lh5-, -lh6- and -lh7- (LZSS with a window of 8,
 * 32 or 64 KiB, the matches and literals coded with Huffman codes sent at
 * the start of every block, as in Haruhiko Okumura's original LHa).
 *
 * The archive comes from the user, so nothing in it is trusted: every
 * header field is checked against the archive's size, the bit reader never
 * reads past the packed data, Huffman tables of impossible code lengths are
 * rejected, nothing is written past the output buffer, and the CRC-16 of
 * every file is checked. There is no malloc: the decoder's tables live in
 * a work buffer of LHA_WORK_SIZE bytes from the caller.
 */
#ifndef AMITHLON_LHA_H
#define AMITHLON_LHA_H

#include <stddef.h>
#include <stdint.h>

void *memcpy(void *to, const void *from, size_t bytes);
void *memset(void *to, int value, size_t bytes);

enum {
    LHA_ERROR_CORRUPT = -1,   /* a damaged header or damaged packed data */
    LHA_ERROR_METHOD = -2,    /* a method other than -lh0-, -lh5-, -lh6-, -lh7-, -lhd- */
    LHA_ERROR_SPACE = -3,     /* the output buffer or the work buffer is too small */
    LHA_ERROR_CRC = -4,       /* unpacked, but the CRC-16 is not the one in the header */
};

struct lha {
    const unsigned char *data;
    unsigned long size;
    unsigned long position; /* of the next header */
};

struct lha_entry {
    char name[512];  /* the path, with "/" between its parts, in the archive's bytes (Latin-1) */
    char method[6];  /* "-lh5-" */
    const unsigned char *packed;
    unsigned long packed_size;
    unsigned long size;
    unsigned int crc16;
    int has_crc;
    int level;       /* of the header */
};

/* The Huffman decoder. Symbols up to 510 (the literals and lengths) and
 * code lengths up to 16 bits. A code of up to LHA_FAST_BITS bits is found
 * in one look at a table; longer ones are worked out from the counts. */
#define LHA_NC 510          /* 256 literals and lengths 3 to 256 */
#define LHA_NT 19           /* code lengths 0 to 16, and the 3 run codes */
#define LHA_NP_MAX 18       /* lh7: offsets of up to 17 bits */
#define LHA_MAX_SYMBOLS LHA_NC
#define LHA_FAST_BITS 10

struct lha_huffman {
    uint16_t fast[1 << LHA_FAST_BITS]; /* symbol << 5 | length, or 0xffff */
    uint16_t count[17];
    uint16_t first[17];                /* the first code of each length */
    uint16_t offset[17];               /* where each length's symbols start in symbols[] */
    uint16_t symbols[LHA_MAX_SYMBOLS];
    uint16_t single;                   /* the symbol, if there is only one and it takes no bits */
    int is_single;
};

struct lha_decoder {
    struct lha_huffman c;   /* literals and lengths */
    struct lha_huffman t;   /* the code lengths of c */
    struct lha_huffman p;   /* offsets */
    unsigned char c_len[LHA_NC];
    unsigned char t_len[LHA_NT + 1];
    unsigned char p_len[LHA_NP_MAX + 1];
    uint16_t crc_table[256];
    /* The bit reader. */
    const unsigned char *in, *in_end;
    uint64_t bits;          /* the next bits are the high ones */
    unsigned int bit_count;
    unsigned long overrun;  /* zero bytes made up past the end of the packed data */
};

#define LHA_WORK_SIZE (sizeof(struct lha_decoder) + 16)

static inline unsigned int lha_le16(const unsigned char *bytes)
{
    return (unsigned int)bytes[0] | (unsigned int)bytes[1] << 8;
}

static inline unsigned long lha_le32(const unsigned char *bytes)
{
    return (unsigned long)bytes[0] | (unsigned long)bytes[1] << 8 | (unsigned long)bytes[2] << 16 |
           (unsigned long)bytes[3] << 24;
}

static inline void lha_open(struct lha *lha, const void *data, unsigned long size)
{
    lha->data = data;
    lha->size = size;
    lha->position = 0;
}

/* Adds bytes of a name to the entry's, "\" and 0xff becoming "/", up to a
 * NUL if there is one. Returns 0, or -1 if it does not fit. */
static inline int lha_name_add(struct lha_entry *entry, unsigned long *length, const unsigned char *bytes,
                               unsigned long count)
{
    for (unsigned long i = 0; i < count; ++i) {
        unsigned char c = bytes[i];

        if (!c)
            break; /* Amiga LhA puts the file's comment after a NUL */
        if (c == '\\' || c == 0xff)
            c = '/';
        if (*length + 1 >= sizeof entry->name)
            return -1;
        entry->name[(*length)++] = (char)c;
    }
    entry->name[*length] = 0;
    return 0;
}

/* Reads the extended headers of levels 1 and 2, from the size field at
 * AT up to END. The names they hold go to DIRECTORY and FILENAME. Returns
 * where the last (empty) size field ends, or 0 if they are damaged. */
static inline unsigned long lha_extended(const struct lha *lha, unsigned long at, unsigned long end,
                                         const unsigned char **directory, unsigned long *directory_length,
                                         const unsigned char **filename, unsigned long *filename_length)
{
    for (unsigned int headers = 0; headers < 1024; ++headers) {
        unsigned long size;

        if (at + 2 > end)
            return 0;
        size = lha_le16(lha->data + at);
        if (!size)
            return at + 2;
        if (size < 3 || size > end - at - 2)
            return 0;
        /* The header is at at + 2: its type, its data, the next size. */
        if (lha->data[at + 2] == 0x01) {
            *filename = lha->data + at + 3;
            *filename_length = size - 3;
        } else if (lha->data[at + 2] == 0x02) {
            *directory = lha->data + at + 3;
            *directory_length = size - 3;
        }
        at += size;
    }
    return 0;
}

/* Reads the next header. Returns 1 and fills in ENTRY, 0 at the end of
 * the archive, or a negative error. */
static inline int lha_next(struct lha *lha, struct lha_entry *entry)
{
    const unsigned char *h, *directory = 0, *filename = 0;
    unsigned long at = lha->position, rest, header, packed, data, length = 0;
    unsigned long directory_length = 0, filename_length = 0;
    unsigned int level;

    memset(entry, 0, sizeof *entry);
    if (at >= lha->size || !lha->data[at])
        return 0;
    rest = lha->size - at;
    h = lha->data + at;
    if (rest < 24)
        return LHA_ERROR_CORRUPT;
    level = h[20];
    entry->level = (int)level;
    memcpy(entry->method, h + 2, 5);
    entry->method[5] = 0;
    if (h[2] != '-' || h[6] != '-')
        return LHA_ERROR_CORRUPT;
    packed = lha_le32(h + 7);
    entry->size = lha_le32(h + 11);
    if (level == 0 || level == 1) {
        unsigned int sum = 0, name_length = h[21];

        header = (unsigned long)h[0] + 2;
        if (header > rest || header < 22 + (unsigned long)name_length + (level ? 5 : 0))
            return LHA_ERROR_CORRUPT;
        for (unsigned long i = 2; i < header; ++i)
            sum += h[i];
        if ((sum & 0xff) != h[1])
            return LHA_ERROR_CORRUPT;
        filename = h + 22;
        filename_length = name_length;
        if (level == 0) {
            if (header >= 24 + (unsigned long)name_length) {
                entry->crc16 = lha_le16(h + 22 + name_length);
                entry->has_crc = 1;
            }
            data = header;
        } else {
            unsigned long end = lha_extended(lha, at + header - 2, lha->size, &directory, &directory_length,
                                             &filename, &filename_length);

            entry->crc16 = lha_le16(h + 22 + name_length);
            entry->has_crc = 1;
            if (!end)
                return LHA_ERROR_CORRUPT;
            data = end - at;
            /* The size in the header counts the extended headers too. */
            if (packed < data - header)
                return LHA_ERROR_CORRUPT;
            packed -= data - header;
        }
    } else if (level == 2) {
        unsigned long end;

        header = lha_le16(h);
        if (header < 26 || header > rest)
            return LHA_ERROR_CORRUPT;
        end = lha_extended(lha, at + 24, at + header, &directory, &directory_length, &filename, &filename_length);
        if (!end)
            return LHA_ERROR_CORRUPT;
        entry->crc16 = lha_le16(h + 21);
        entry->has_crc = 1;
        data = header;
    } else
        return LHA_ERROR_CORRUPT;
    if (packed > rest - data)
        return LHA_ERROR_CORRUPT;
    if (directory_length) {
        if (lha_name_add(entry, &length, directory, directory_length))
            return LHA_ERROR_CORRUPT;
        if (length && entry->name[length - 1] != '/' && lha_name_add(entry, &length, (const unsigned char *)"/", 1))
            return LHA_ERROR_CORRUPT;
    }
    if (lha_name_add(entry, &length, filename, filename_length))
        return LHA_ERROR_CORRUPT;
    entry->packed = lha->data + at + data;
    entry->packed_size = packed;
    lha->position = at + data + packed;
    return 1;
}

/* LHA's CRC-16: polynomial 0xa001, reflected, starting at 0. */
static inline void lha_crc_init(uint16_t *table)
{
    for (unsigned int i = 0; i < 256; ++i) {
        unsigned int crc = i;

        for (int k = 0; k < 8; ++k)
            crc = crc & 1 ? (crc >> 1) ^ 0xa001 : crc >> 1;
        table[i] = (uint16_t)crc;
    }
}

static inline unsigned int lha_crc(const uint16_t *table, const unsigned char *bytes, unsigned long length)
{
    unsigned int crc = 0;

    for (unsigned long i = 0; i < length; ++i)
        crc = table[(crc ^ bytes[i]) & 0xff] ^ (crc >> 8);
    return crc;
}

/* The bit reader: at least 32 bits are in the buffer after a refill. Past
 * the end of the packed data come zeros, which are counted. */
static inline void lha_refill(struct lha_decoder *d)
{
    while (d->bit_count <= 56) {
        uint64_t byte = 0;

        if (d->in < d->in_end)
            byte = *d->in++;
        else
            ++d->overrun;
        d->bits |= byte << (56 - d->bit_count);
        d->bit_count += 8;
    }
}

static inline unsigned int lha_peek16(struct lha_decoder *d)
{
    if (d->bit_count < 16)
        lha_refill(d);
    return (unsigned int)(d->bits >> 48);
}

static inline void lha_skip(struct lha_decoder *d, unsigned int count)
{
    if (d->bit_count < count)
        lha_refill(d);
    d->bits <<= count;
    d->bit_count -= count;
}

/* Up to 16 bits. */
static inline unsigned int lha_bits(struct lha_decoder *d, unsigned int count)
{
    unsigned int value;

    if (!count)
        return 0;
    if (d->bit_count < count)
        lha_refill(d);
    value = (unsigned int)(d->bits >> (64 - count));
    d->bits <<= count;
    d->bit_count -= count;
    return value;
}

/* Builds the decoder of a canonical code, from the length of each symbol's
 * code (0: unused). Codes are given out shortest first, and in the order
 * of the symbols among codes of a length, as LHA's make_table does. A set
 * of lengths with more codes than fit is rejected; one with fewer is taken,
 * but the codes that are left out are errors when met. Returns 0 or -1. */
static inline int lha_build(struct lha_huffman *h, const unsigned char *lengths, unsigned int n)
{
    unsigned int code = 0, used = 0;
    uint16_t next[17];

    if (n > LHA_MAX_SYMBOLS)
        return -1;
    memset(h->count, 0, sizeof h->count);
    h->is_single = 0;
    for (unsigned int i = 0; i < n; ++i) {
        if (lengths[i] > 16)
            return -1;
        h->count[lengths[i]]++;
    }
    h->count[0] = 0;
    for (unsigned int length = 1; length <= 16; ++length) {
        /* All codes of this length must fit in LENGTH bits. */
        if (code + h->count[length] > (1u << length))
            return -1;
        h->first[length] = (uint16_t)code;
        h->offset[length] = (uint16_t)used;
        next[length] = (uint16_t)used;
        used += h->count[length];
        code = (code + h->count[length]) << 1;
    }
    for (unsigned int i = 0; i < n; ++i)
        if (lengths[i])
            h->symbols[next[lengths[i]]++] = (uint16_t)i;
    memset(h->fast, 0xff, sizeof h->fast);
    for (unsigned int length = 1; length <= LHA_FAST_BITS; ++length)
        for (unsigned int k = 0; k < h->count[length]; ++k) {
            unsigned int start = (unsigned int)(h->first[length] + k) << (LHA_FAST_BITS - length);
            unsigned int stop = start + (1u << (LHA_FAST_BITS - length));
            uint16_t value = (uint16_t)((unsigned int)h->symbols[h->offset[length] + k] << 5 | length);

            for (unsigned int j = start; j < stop; ++j)
                h->fast[j] = value;
        }
    return 0;
}

/* A code whose only symbol takes no bits. */
static inline void lha_build_single(struct lha_huffman *h, unsigned int symbol)
{
    h->is_single = 1;
    h->single = (uint16_t)symbol;
}

/* Reads a symbol. Returns it, or -1 for a code that is not in the table. */
static inline int lha_decode(struct lha_decoder *d, const struct lha_huffman *h)
{
    unsigned int peek, entry;

    if (h->is_single)
        return h->single;
    peek = lha_peek16(d);
    entry = h->fast[peek >> (16 - LHA_FAST_BITS)];
    if (entry != 0xffff) {
        lha_skip(d, entry & 31);
        return (int)(entry >> 5);
    }
    for (unsigned int length = LHA_FAST_BITS + 1; length <= 16; ++length) {
        unsigned int code = peek >> (16 - length), index = code - h->first[length];

        if (code >= h->first[length] && index < h->count[length]) {
            lha_skip(d, length);
            return h->symbols[h->offset[length] + index];
        }
    }
    return -1;
}

/* Reads the code lengths of the t or p code: N of them, each in 3 bits or,
 * for 7 and up, 7 followed by a 1 bit for each step above 7 and a 0. After
 * the SPECIAL'th come 2 bits of a count of zero lengths. */
static inline int lha_read_pt(struct lha_decoder *d, struct lha_huffman *h, unsigned char *lengths,
                              unsigned int nn, unsigned int nbit, unsigned int special)
{
    unsigned int n = lha_bits(d, nbit), i = 0;

    if (!n) {
        unsigned int symbol = lha_bits(d, nbit);

        if (symbol >= nn)
            return -1;
        memset(lengths, 0, nn);
        lha_build_single(h, symbol);
        return 0;
    }
    if (n > nn)
        return -1;
    while (i < n) {
        unsigned int peek = lha_peek16(d), c = peek >> 13;

        if (c == 7) {
            unsigned int mask = 1u << 12;

            while (mask & peek) {
                mask >>= 1;
                ++c;
            }
            if (c > 16)
                return -1;
            lha_skip(d, c - 3);
        } else
            lha_skip(d, 3);
        lengths[i++] = (unsigned char)c;
        if (i == special) {
            unsigned int zeros = lha_bits(d, 2);

            if (i + zeros > n)
                return -1;
            while (zeros--)
                lengths[i++] = 0;
        }
    }
    while (i < nn)
        lengths[i++] = 0;
    return lha_build(h, lengths, nn);
}

/* Reads the code lengths of the c code, themselves coded with the t code. */
static inline int lha_read_c(struct lha_decoder *d)
{
    unsigned int n = lha_bits(d, 9), i = 0;

    if (!n) {
        unsigned int symbol = lha_bits(d, 9);

        if (symbol >= LHA_NC)
            return -1;
        memset(d->c_len, 0, LHA_NC);
        lha_build_single(&d->c, symbol);
        return 0;
    }
    if (n > LHA_NC)
        return -1;
    while (i < n) {
        int c = lha_decode(d, &d->t);

        if (c < 0)
            return -1;
        if (c <= 2) {
            unsigned int zeros = c == 0 ? 1 : c == 1 ? lha_bits(d, 4) + 3 : lha_bits(d, 9) + 20;

            if (i + zeros > n)
                return -1;
            while (zeros--)
                d->c_len[i++] = 0;
        } else
            d->c_len[i++] = (unsigned char)(c - 2);
    }
    while (i < LHA_NC)
        d->c_len[i++] = 0;
    return lha_build(&d->c, d->c_len, LHA_NC);
}

/* Unpacks -lh5-, -lh6- or -lh7- data. Returns 0 or -1. */
static inline int lha_unpack(struct lha_decoder *d, unsigned int np, unsigned int pbit, unsigned char *out,
                             unsigned long size)
{
    unsigned long at = 0;
    unsigned int block = 0;

    while (at < size) {
        int c;

        if (!block) {
            block = lha_bits(d, 16);
            if (!block || lha_read_pt(d, &d->t, d->t_len, LHA_NT, 5, 3) || lha_read_c(d) ||
                lha_read_pt(d, &d->p, d->p_len, np, pbit, 0))
                return -1;
        }
        --block;
        c = lha_decode(d, &d->c);
        if (c < 0)
            return -1;
        if (c < 256)
            out[at++] = (unsigned char)c;
        else {
            unsigned long length = (unsigned long)c - 253, distance;
            int p = lha_decode(d, &d->p);

            if (p < 0)
                return -1;
            distance = p ? (1ul << (p - 1)) + lha_bits(d, (unsigned int)p - 1) : 0;
            distance += 1;
            if (length > size - at)
                return -1;
            if (distance > at) {
                /* Before the start: LHA's window starts out as spaces. */
                for (; length && distance > at; --length, ++at)
                    out[at] = ' ';
            }
            {
                unsigned char *to = out + at;
                const unsigned char *from = to - distance;

                at += length;
                if (distance >= length)
                    memcpy(to, from, length);
                else
                    while (length--)
                        *to++ = *from++;
            }
        }
        /* Made-up zeros past the end mean the data was cut short. */
        if (d->overrun > 16)
            return -1;
    }
    return 0;
}

/* Unpacks a file into OUT. Returns its length, or a negative error. */
static inline long lha_extract(const struct lha_entry *entry, unsigned char *out, unsigned long capacity, void *work,
                               unsigned long work_size)
{
    struct lha_decoder *d;
    unsigned int np, pbit;
    const char *m = entry->method;
    uintptr_t align = (16 - ((uintptr_t)work & 15)) & 15;

    if (m[0] != '-' || m[1] != 'l' || m[2] != 'h' || m[4] != '-')
        return LHA_ERROR_METHOD;
    if (m[3] == 'd')
        return 0; /* a directory */
    if (entry->size > capacity || (long)entry->size < 0)
        return LHA_ERROR_SPACE;
    if (!work || work_size < LHA_WORK_SIZE)
        return LHA_ERROR_SPACE;
    d = (struct lha_decoder *)(void *)((unsigned char *)work + align);
    lha_crc_init(d->crc_table);
    switch (m[3]) {
    case '0':
        if (entry->packed_size != entry->size)
            return LHA_ERROR_CORRUPT;
        memcpy(out, entry->packed, entry->size);
        break;
    case '5':
        np = 14, pbit = 4;
        goto unpack;
    case '6':
        np = 16, pbit = 5;
        goto unpack;
    case '7':
        np = 17, pbit = 5;
    unpack:
        d->in = entry->packed;
        d->in_end = entry->packed + entry->packed_size;
        d->bits = 0;
        d->bit_count = 0;
        d->overrun = 0;
        if (lha_unpack(d, np, pbit, out, entry->size))
            return LHA_ERROR_CORRUPT;
        break;
    default:
        return LHA_ERROR_METHOD;
    }
    if (entry->has_crc && lha_crc(d->crc_table, out, entry->size) != entry->crc16)
        return LHA_ERROR_CRC;
    return (long)entry->size;
}

#endif
