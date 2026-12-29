/* SPDX-License-Identifier: GPL-2.0-only */
/* Host test of userspace/originals/sha256.h.
 *
 *   test_sha256 FILE...   prints "DIGEST  FILE" for each file, as shasum -a 256
 *                         does, hashing each in pieces of varying sizes
 *   test_sha256 -s TEXT   the digest of TEXT
 *
 * run.sh compares the output with shasum's.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../userspace/originals/sha256.h"

int main(int argc, char **argv)
{
    unsigned char digest[32];
    char text[65];
    struct sha256_state state;
    int status = 0;

    if (argc == 3 && !strcmp(argv[1], "-s")) {
        sha256_init(&state);
        sha256_update(&state, argv[2], strlen(argv[2]));
        sha256_final(&state, digest);
        sha256_hex(digest, text);
        printf("%s\n", text);
        return 0;
    }
    for (int i = 1; i < argc; ++i) {
        FILE *file = fopen(argv[i], "rb");
        unsigned char *data;
        long length;
        unsigned long at = 0, piece = 1;

        if (!file || fseek(file, 0, SEEK_END) || (length = ftell(file)) < 0) {
            perror(argv[i]);
            return 2;
        }
        rewind(file);
        data = malloc((size_t)length + 1);
        if (!data || fread(data, 1, (size_t)length, file) != (size_t)length) {
            perror(argv[i]);
            return 2;
        }
        fclose(file);

        /* In pieces of 1, 2, 3, ... 200, 1, 2, ... bytes, to cross block
         * boundaries every way; then all at once, which must agree. */
        sha256_init(&state);
        while (at < (unsigned long)length) {
            unsigned long take = (unsigned long)length - at < piece ? (unsigned long)length - at : piece;

            sha256_update(&state, data + at, take);
            at += take;
            piece = piece % 200 + 1;
        }
        sha256_final(&state, digest);
        sha256_hex(digest, text);
        sha256_init(&state);
        sha256_update(&state, data, (unsigned long)length);
        sha256_final(&state, digest);
        if (!sha256_equal_hex(digest, text)) {
            fprintf(stderr, "%s: piecewise and whole digests differ\n", argv[i]);
            status = 1;
        }
        text[0] = text[0] == 'f' ? 'e' : 'f';
        if (sha256_equal_hex(digest, text)) {
            fprintf(stderr, "%s: sha256_equal_hex accepts a wrong digest\n", argv[i]);
            status = 1;
        }
        sha256_hex(digest, text);
        for (int c = 0; c < 64; ++c)
            if (text[c] >= 'a')
                text[c] = (char)(text[c] - 32);
        if (!sha256_equal_hex(digest, text)) {
            fprintf(stderr, "%s: sha256_equal_hex refuses upper case\n", argv[i]);
            status = 1;
        }
        sha256_hex(digest, text);
        printf("%s  %s\n", text, argv[i]);
        free(data);
    }
    return status;
}
