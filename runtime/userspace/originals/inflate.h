/* SPDX-License-Identifier: GPL-2.0-only */
/* Unpacks a gzip file held in memory (RFC 1951 and RFC 1952): the initial
 * RAM disk of the Amithlon CD, isolinux/bigird.gz, from which the files of
 * the original are taken. Stored, fixed and dynamic Huffman blocks are all
 * understood; a file of more than one gzip member is read only up to the
 * end of the first.
 *
 * A wrong CRC-32 in the trailer is not an error: the data is unpacked all
 * the same and the caller is told, because a known copy of the CD has a few
 * damaged bytes in it, which are set right afterwards.
 *
 * Huffman codes are decoded through a table indexed by the next FAST_BITS
 * bits of input, which holds every code of up to that length; the few
 * longer codes are decoded a bit at a time from the counts of codes of
 * each length, as zlib's "puff" does.
 */
#ifndef AMITHLON_ORIGINALS_INFLATE_H
#define AMITHLON_ORIGINALS_INFLATE_H

#include <stddef.h>
#include <stdint.h>

/* Provided by the program (sys.h); the names are in brackets so that a
 * libc's string.h, which may define them as macros, can come first. */
void *(memcpy)(void *to, const void *from, size_t bytes);
void *(memset)(void *to, int value, size_t bytes);

#define GUNZIP_BAD_HEADER -1
#define GUNZIP_CORRUPT -2
#define GUNZIP_NO_ROOM -3
#define GUNZIP_TRUNCATED -4

#define INFLATE_FAST_BITS 10
#define INFLATE_MAX_BITS 15

/* The CRC-32 of zlib and gzip (reflected polynomial 0xedb88320). Start
 * with 0; the result of one call may be given to the next to go on.
 */
static inline unsigned int crc32_update(unsigned int crc, const void *data, unsigned long length)
{
    static uint32_t table[256];
    static int table_ready;
    const unsigned char *bytes = data;
    uint32_t value = ~(uint32_t)crc;

    if (!table_ready) {
        for (uint32_t n = 0; n < 256; ++n) {
            uint32_t entry = n;

            for (int bit = 0; bit < 8; ++bit)
                entry = entry & 1 ? (entry >> 1) ^ 0xedb88320u : entry >> 1;
            table[n] = entry;
        }
        table_ready = 1;
    }
    while (length--)
        value = table[(value ^ *bytes++) & 0xff] ^ (value >> 8);
    return ~value;
}

struct inflate_huffman {
    uint16_t count[INFLATE_MAX_BITS + 1];   /* codes of each length */
    uint16_t symbol[288];                   /* symbols, ordered by code */
    uint16_t fast[1 << INFLATE_FAST_BITS];  /* symbol << 4 | length; 0: a longer code */
};

struct inflate_state {
    const unsigned char *in;
    unsigned long in_length, in_used;
    unsigned char *out;
    unsigned long out_capacity, out_used;
    uint64_t bits;              /* bits read from in but not yet used, lowest first */
    unsigned int bit_count;
};

static inline void inflate_refill(struct inflate_state *state)
{
    while (state->bit_count <= 56 && state->in_used < state->in_length) {
        state->bits |= (uint64_t)state->in[state->in_used++] << state->bit_count;
        state->bit_count += 8;
    }
}

/* Takes COUNT (up to 32) bits. Returns them, or -4 if the input ends first. */
static inline long inflate_bits(struct inflate_state *state, unsigned int count)
{
    long value;

    if (state->bit_count < count) {
        inflate_refill(state);
        if (state->bit_count < count)
            return GUNZIP_TRUNCATED;
    }
    value = (long)(state->bits & ((1ull << count) - 1));
    state->bits >>= count;
    state->bit_count -= count;
    return value;
}

/* Builds the decoding tables of a code from the length of the code of each
 * symbol (0: not used). Returns 0 if the code is complete, a positive number
 * if it is incomplete, or -2 if it has more codes than it can (it is
 * over-subscribed).
 */
static inline int inflate_build(struct inflate_huffman *code, const unsigned char *lengths,
                                unsigned int symbols)
{
    uint16_t offset[INFLATE_MAX_BITS + 2], next[INFLATE_MAX_BITS + 1];
    unsigned int length, symbol, value = 0;
    int left = 1;

    memset(code->count, 0, sizeof(code->count));
    memset(code->fast, 0, sizeof(code->fast));
    for (symbol = 0; symbol < symbols; ++symbol)
        ++code->count[lengths[symbol]];
    for (length = 1; length <= INFLATE_MAX_BITS; ++length) {
        left = left * 2 - code->count[length];
        if (left < 0)
            return GUNZIP_CORRUPT;
    }
    offset[1] = 0;
    for (length = 1; length <= INFLATE_MAX_BITS; ++length)
        offset[length + 1] = (uint16_t)(offset[length] + code->count[length]);
    for (symbol = 0; symbol < symbols; ++symbol)
        if (lengths[symbol])
            code->symbol[offset[lengths[symbol]]++] = (uint16_t)symbol;

    /* The first code of each length, as the canonical Huffman code assigns
     * them; then each short code, bit-reversed because deflate packs codes
     * from their highest bit, fills every table entry it is a prefix of. */
    for (length = 1; length <= INFLATE_MAX_BITS; ++length) {
        next[length] = (uint16_t)value;
        value = (value + code->count[length]) << 1;
    }
    for (symbol = 0; symbol < symbols; ++symbol) {
        unsigned int reversed = 0, bit, fill;

        length = lengths[symbol];
        if (!length || length > INFLATE_FAST_BITS) {
            if (length)
                ++next[length];
            continue;
        }
        value = next[length]++;
        for (bit = 0; bit < length; ++bit)
            reversed |= ((value >> bit) & 1) << (length - 1 - bit);
        for (fill = reversed; fill < (1u << INFLATE_FAST_BITS); fill += 1u << length)
            code->fast[fill] = (uint16_t)(symbol << 4 | length);
    }
    return left;
}

/* Decodes one symbol. Returns it, -2 if the bits are no code, or -4 if the
 * input ends first.
 */
static inline long inflate_decode(struct inflate_state *state, const struct inflate_huffman *code)
{
    unsigned int entry, length, value = 0, first = 0, index = 0;

    if (state->bit_count < INFLATE_MAX_BITS)
        inflate_refill(state);
    entry = code->fast[state->bits & ((1u << INFLATE_FAST_BITS) - 1)];
    if (entry && (entry & 15) <= state->bit_count) {
        state->bits >>= entry & 15;
        state->bit_count -= entry & 15;
        return (long)(entry >> 4);
    }
    for (length = 1; length <= INFLATE_MAX_BITS; ++length) {
        unsigned int count = code->count[length];

        if (length > state->bit_count)
            return GUNZIP_TRUNCATED;
        value |= (unsigned int)(state->bits >> (length - 1)) & 1;
        if (value - first < count) {
            state->bits >>= length;
            state->bit_count -= length;
            return code->symbol[index + value - first];
        }
        index += count;
        first = (first + count) << 1;
        value <<= 1;
    }
    return GUNZIP_CORRUPT;
}

static const uint16_t inflate_length_base[29] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258,
};
static const unsigned char inflate_length_extra[29] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
};
static const uint16_t inflate_distance_base[30] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
    257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577,
};
static const unsigned char inflate_distance_extra[30] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
};

/* Decodes the symbols of a Huffman block, up to its end-of-block symbol. */
static inline long inflate_codes(struct inflate_state *state, const struct inflate_huffman *lengths,
                                 const struct inflate_huffman *distances)
{
    for (;;) {
        long symbol = inflate_decode(state, lengths), extra;
        unsigned long length, distance;
        unsigned char *to;
        const unsigned char *from;

        if (symbol < 0)
            return symbol;
        if (symbol < 256) {
            if (state->out_used >= state->out_capacity)
                return GUNZIP_NO_ROOM;
            state->out[state->out_used++] = (unsigned char)symbol;
            continue;
        }
        if (symbol == 256)
            return 0;
        symbol -= 257;
        if (symbol >= 29)
            return GUNZIP_CORRUPT;
        extra = inflate_bits(state, inflate_length_extra[symbol]);
        if (extra < 0)
            return extra;
        length = inflate_length_base[symbol] + (unsigned long)extra;
        symbol = inflate_decode(state, distances);
        if (symbol < 0)
            return symbol;
        if (symbol >= 30)
            return GUNZIP_CORRUPT;
        extra = inflate_bits(state, inflate_distance_extra[symbol]);
        if (extra < 0)
            return extra;
        distance = inflate_distance_base[symbol] + (unsigned long)extra;
        if (distance > state->out_used)
            return GUNZIP_CORRUPT;
        if (length > state->out_capacity - state->out_used)
            return GUNZIP_NO_ROOM;
        to = state->out + state->out_used;
        from = to - distance;
        state->out_used += length;
        if (distance >= length) {
            memcpy(to, from, length);
        } else {
            while (length--) *to++ = *from++;
        }
    }
}

/* A stored block: the bits left of the current byte are dropped, and the
 * whole bytes already read into the bit buffer are given back.
 */
static inline long inflate_stored(struct inflate_state *state)
{
    unsigned long length;
    const unsigned char *at;

    state->in_used -= state->bit_count / 8;
    state->bits = 0;
    state->bit_count = 0;
    if (state->in_length - state->in_used < 4)
        return GUNZIP_TRUNCATED;
    at = state->in + state->in_used;
    length = (unsigned long)at[0] | (unsigned long)at[1] << 8;
    if ((at[2] ^ 0xff) != at[0] || (at[3] ^ 0xff) != at[1])
        return GUNZIP_CORRUPT;
    state->in_used += 4;
    if (state->in_length - state->in_used < length)
        return GUNZIP_TRUNCATED;
    if (state->out_capacity - state->out_used < length)
        return GUNZIP_NO_ROOM;
    memcpy(state->out + state->out_used, state->in + state->in_used, length);
    state->in_used += length;
    state->out_used += length;
    return 0;
}

static inline long inflate_fixed(struct inflate_state *state)
{
    struct inflate_huffman lengths, distances;
    unsigned char code_lengths[288];
    unsigned int symbol;

    for (symbol = 0; symbol < 144; ++symbol) code_lengths[symbol] = 8;
    for (; symbol < 256; ++symbol) code_lengths[symbol] = 9;
    for (; symbol < 280; ++symbol) code_lengths[symbol] = 7;
    for (; symbol < 288; ++symbol) code_lengths[symbol] = 8;
    (void)inflate_build(&lengths, code_lengths, 288);
    for (symbol = 0; symbol < 30; ++symbol) code_lengths[symbol] = 5;
    (void)inflate_build(&distances, code_lengths, 30);
    return inflate_codes(state, &lengths, &distances);
}

static inline long inflate_dynamic(struct inflate_state *state)
{
    static const unsigned char order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15,
    };
    struct inflate_huffman lengths, distances;
    unsigned char code_lengths[286 + 30];
    long value, symbol;
    unsigned int literal_count, distance_count, header_count, index;
    int result;

    if ((value = inflate_bits(state, 14)) < 0)
        return value;
    literal_count = (unsigned int)(value & 31) + 257;
    distance_count = (unsigned int)((value >> 5) & 31) + 1;
    header_count = (unsigned int)(value >> 10) + 4;
    if (literal_count > 286 || distance_count > 30)
        return GUNZIP_CORRUPT;

    /* The code in which the lengths of the other two codes are written. */
    memset(code_lengths, 0, 19);
    for (index = 0; index < header_count; ++index) {
        if ((value = inflate_bits(state, 3)) < 0)
            return value;
        code_lengths[order[index]] = (unsigned char)value;
    }
    if (inflate_build(&lengths, code_lengths, 19) != 0)
        return GUNZIP_CORRUPT;

    for (index = 0; index < literal_count + distance_count;) {
        unsigned int repeat, repeated = 0;

        if ((symbol = inflate_decode(state, &lengths)) < 0)
            return symbol;
        if (symbol < 16) {
            code_lengths[index++] = (unsigned char)symbol;
            continue;
        }
        if (symbol == 16) {
            if (!index)
                return GUNZIP_CORRUPT;
            repeated = code_lengths[index - 1];
            value = inflate_bits(state, 2);
            repeat = 3;
        } else if (symbol == 17) {
            value = inflate_bits(state, 3);
            repeat = 3;
        } else {
            value = inflate_bits(state, 7);
            repeat = 11;
        }
        if (value < 0)
            return value;
        repeat += (unsigned int)value;
        if (index + repeat > literal_count + distance_count)
            return GUNZIP_CORRUPT;
        while (repeat--) code_lengths[index++] = (unsigned char)repeated;
    }
    if (!code_lengths[256])
        return GUNZIP_CORRUPT;

    /* An incomplete code is allowed only if it has no more than one code,
     * of one bit (as zlib and puff allow). */
    result = inflate_build(&lengths, code_lengths, literal_count);
    if (result < 0 || (result > 0 && literal_count != lengths.count[0] + lengths.count[1]))
        return GUNZIP_CORRUPT;
    result = inflate_build(&distances, code_lengths + literal_count, distance_count);
    if (result < 0 || (result > 0 && distance_count != distances.count[0] + distances.count[1]))
        return GUNZIP_CORRUPT;
    return inflate_codes(state, &lengths, &distances);
}

/* Unpacks raw deflate data. Returns the number of bytes written, or a
 * negative GUNZIP_ error; *in_used is set to the bytes of input used.
 */
static inline long inflate_raw(const unsigned char *in, unsigned long in_length, unsigned long *in_used,
                               unsigned char *out, unsigned long out_capacity)
{
    struct inflate_state state;
    long last, type, result;

    state.in = in;
    state.in_length = in_length;
    state.in_used = 0;
    state.out = out;
    state.out_capacity = out_capacity;
    state.out_used = 0;
    state.bits = 0;
    state.bit_count = 0;
    do {
        if ((last = inflate_bits(&state, 1)) < 0)
            return last;
        if ((type = inflate_bits(&state, 2)) < 0)
            return type;
        if (type == 0)
            result = inflate_stored(&state);
        else if (type == 1)
            result = inflate_fixed(&state);
        else if (type == 2)
            result = inflate_dynamic(&state);
        else
            result = GUNZIP_CORRUPT;
        if (result < 0)
            return result;
    } while (!last);
    *in_used = state.in_used - state.bit_count / 8;
    return (long)state.out_used;
}

static inline int gzip_magic(const unsigned char *in, unsigned long length)
{
    return length >= 18 && in[0] == 0x1f && in[1] == 0x8b && in[2] == 8;
}

static inline unsigned long gzip_le32(const unsigned char *at)
{
    return (unsigned long)at[0] | (unsigned long)at[1] << 8 | (unsigned long)at[2] << 16 |
           (unsigned long)at[3] << 24;
}

/* The size of the unpacked data, as the trailer gives it (modulo 4 GB), or
 * -1 if this is not a gzip file.
 */
static inline long gzip_size(const unsigned char *in, unsigned long length)
{
    if (!gzip_magic(in, length))
        return GUNZIP_BAD_HEADER;
    return (long)gzip_le32(in + length - 4);
}

/* Unpacks the first member of a gzip file into OUT. Returns the number of
 * bytes written, or -1 (not a gzip file, or a header with flags no version
 * of gzip sets), -2 (corrupt data), -3 (OUT is too small) or -4 (the input
 * ends early). *crc_ok is set to 1 if the CRC-32 and the length in the
 * trailer are those of the data, otherwise 0; either way the data is all
 * there.
 */
static inline long gunzip(const unsigned char *in, unsigned long in_length, unsigned char *out,
                          unsigned long out_capacity, int *crc_ok)
{
    unsigned long at = 10, used;
    unsigned char flags;
    long written;

    *crc_ok = 0;
    if (!gzip_magic(in, in_length))
        return GUNZIP_BAD_HEADER;
    flags = in[3];
    if (flags & 0xe0)
        return GUNZIP_BAD_HEADER;
    if (flags & 4) {
        unsigned long extra;

        if (in_length - at < 2)
            return GUNZIP_TRUNCATED;
        extra = (unsigned long)in[at] | (unsigned long)in[at + 1] << 8;
        at += 2;
        if (in_length - at < extra)
            return GUNZIP_TRUNCATED;
        at += extra;
    }
    for (unsigned int field = 8; field <= 16; field <<= 1) {
        if (!(flags & field))
            continue;
        while (at < in_length && in[at]) ++at;
        if (at >= in_length)
            return GUNZIP_TRUNCATED;
        ++at;
    }
    if (flags & 2) {
        if (in_length - at < 2)
            return GUNZIP_TRUNCATED;
        at += 2;
    }
    written = inflate_raw(in + at, in_length - at, &used, out, out_capacity);
    if (written < 0)
        return written;
    at += used;
    if (in_length - at < 8)
        return GUNZIP_TRUNCATED;
    *crc_ok = gzip_le32(in + at) == crc32_update(0, out, (unsigned long)written) &&
              gzip_le32(in + at + 4) == ((unsigned long)written & 0xffffffffUL);
    return written;
}

#endif
