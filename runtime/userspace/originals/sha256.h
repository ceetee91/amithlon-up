/* SPDX-License-Identifier: GPL-2.0-only */
/* SHA-256 (FIPS 180-4), for checking that the files taken from the user's
 * own copy of Amithlon are the ones this port was made for: the digests to
 * compare with are those of payload.sha256. Data may be given in pieces of
 * any length. Nothing here is secret, so no care is taken to run in
 * constant time.
 */
#ifndef AMITHLON_ORIGINALS_SHA256_H
#define AMITHLON_ORIGINALS_SHA256_H

#include <stddef.h>
#include <stdint.h>

/* Provided by the program (sys.h); the names are in brackets so that a
 * libc's string.h, which may define them as macros, can come first. */
void *(memcpy)(void *to, const void *from, size_t bytes);
void *(memset)(void *to, int value, size_t bytes);

struct sha256_state {
    uint32_t hash[8];
    uint64_t length;            /* bytes given so far */
    unsigned char block[64];    /* the part of a block not yet hashed */
    unsigned int used;          /* bytes in block */
};

static const uint32_t sha256_constants[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

static inline uint32_t sha256_rotate(uint32_t value, unsigned int bits)
{
    return (value >> bits) | (value << (32 - bits));
}

/* Hashes one block of 64 bytes into the state. */
static inline void sha256_block(struct sha256_state *state, const unsigned char *block)
{
    uint32_t w[64], a, b, c, d, e, f, g, h;
    unsigned int i;

    for (i = 0; i < 16; ++i)
        w[i] = (uint32_t)block[4 * i] << 24 | (uint32_t)block[4 * i + 1] << 16 |
               (uint32_t)block[4 * i + 2] << 8 | (uint32_t)block[4 * i + 3];
    for (i = 16; i < 64; ++i) {
        uint32_t s0 = sha256_rotate(w[i - 15], 7) ^ sha256_rotate(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = sha256_rotate(w[i - 2], 17) ^ sha256_rotate(w[i - 2], 19) ^ (w[i - 2] >> 10);

        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = state->hash[0];
    b = state->hash[1];
    c = state->hash[2];
    d = state->hash[3];
    e = state->hash[4];
    f = state->hash[5];
    g = state->hash[6];
    h = state->hash[7];
    for (i = 0; i < 64; ++i) {
        uint32_t s1 = sha256_rotate(e, 6) ^ sha256_rotate(e, 11) ^ sha256_rotate(e, 25);
        uint32_t choice = (e & f) ^ (~e & g);
        uint32_t t1 = h + s1 + choice + sha256_constants[i] + w[i];
        uint32_t s0 = sha256_rotate(a, 2) ^ sha256_rotate(a, 13) ^ sha256_rotate(a, 22);
        uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = s0 + majority;

        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    state->hash[0] += a;
    state->hash[1] += b;
    state->hash[2] += c;
    state->hash[3] += d;
    state->hash[4] += e;
    state->hash[5] += f;
    state->hash[6] += g;
    state->hash[7] += h;
}

static inline void sha256_init(struct sha256_state *state)
{
    static const uint32_t start[8] = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
    };

    memcpy(state->hash, start, sizeof(start));
    state->length = 0;
    state->used = 0;
}

static inline void sha256_update(struct sha256_state *state, const void *data, unsigned long length)
{
    const unsigned char *bytes = data;

    state->length += length;
    if (state->used) {
        unsigned long take = 64 - state->used;

        if (take > length)
            take = length;
        memcpy(state->block + state->used, bytes, take);
        state->used += (unsigned int)take;
        bytes += take;
        length -= take;
        if (state->used < 64)
            return;
        sha256_block(state, state->block);
        state->used = 0;
    }
    for (; length >= 64; bytes += 64, length -= 64)
        sha256_block(state, bytes);
    if (length) {
        memcpy(state->block, bytes, length);
        state->used = (unsigned int)length;
    }
}

/* Pads the last block, as the standard asks, and writes the digest. The
 * state must be set up again with sha256_init before it is used again.
 */
static inline void sha256_final(struct sha256_state *state, unsigned char digest[32])
{
    uint64_t bits = state->length * 8;
    unsigned int i;

    state->block[state->used++] = 0x80;
    if (state->used > 56) {
        memset(state->block + state->used, 0, 64 - state->used);
        sha256_block(state, state->block);
        state->used = 0;
    }
    memset(state->block + state->used, 0, 56 - state->used);
    for (i = 0; i < 8; ++i)
        state->block[56 + i] = (unsigned char)(bits >> (56 - 8 * i));
    sha256_block(state, state->block);
    for (i = 0; i < 32; ++i)
        digest[i] = (unsigned char)(state->hash[i / 4] >> (24 - 8 * (i % 4)));
}

/* The digest as 64 lowercase hex digits and a NUL. */
static inline void sha256_hex(const unsigned char digest[32], char text[65])
{
    static const char digits[] = "0123456789abcdef";
    unsigned int i;

    for (i = 0; i < 32; ++i) {
        text[2 * i] = digits[digest[i] >> 4];
        text[2 * i + 1] = digits[digest[i] & 15];
    }
    text[64] = 0;
}

/* Whether the digest is the one written in hex (either case) in HEX, which
 * must be exactly 64 digits long, ending there or at any character that is
 * not a hex digit (a space, as in payload.sha256, or a NUL). Returns 1 or 0.
 */
static inline int sha256_equal_hex(const unsigned char digest[32], const char *hex)
{
    unsigned int i;

    for (i = 0; i < 64; ++i) {
        char c = hex[i];
        unsigned int value;

        if (c >= '0' && c <= '9')
            value = (unsigned int)(c - '0');
        else if (c >= 'a' && c <= 'f')
            value = (unsigned int)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            value = (unsigned int)(c - 'A' + 10);
        else
            return 0;
        if (value != (i % 2 ? digest[i / 2] & 15u : (unsigned int)digest[i / 2] >> 4))
            return 0;
    }
    return !((hex[64] >= '0' && hex[64] <= '9') || (hex[64] >= 'a' && hex[64] <= 'f') ||
             (hex[64] >= 'A' && hex[64] <= 'F'));
}

#endif
