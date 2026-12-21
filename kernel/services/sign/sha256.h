/* SHA-256 (FIPS 180-4) of one block of memory. */
#ifndef EMBRIN_SHA256_H
#define EMBRIN_SHA256_H

#include <stdint.h>

#define SHA256_BYTES 32U

/* A hash worked out piece by piece, for data too large to hold at once. */
typedef struct {
    uint32_t state[8];
    uint8_t block[64];
    uint32_t fill;
    uint64_t total;
} sha256_t;

/* Starts a hash. */
void sha256_begin(sha256_t *c);
/* Adds the next len bytes. */
void sha256_add(sha256_t *c, const uint8_t *data, uint32_t len);
/* Finishes: writes the 32-byte hash to out. */
void sha256_end(sha256_t *c, uint8_t out[SHA256_BYTES]);
/* Writes the 32-byte hash of data to out. */
void sha256(const uint8_t *data, uint32_t len, uint8_t out[SHA256_BYTES]);

#endif
