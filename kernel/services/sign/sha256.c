#include "sha256.h"

#include <string.h>

static uint32_t rotr(uint32_t x, unsigned n)
{
    return (x >> n) | (x << (32U - n));
}

static void block(uint32_t state[8], const uint8_t *p)
{
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4,
        0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
        0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f,
        0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
        0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
        0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
        0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116,
        0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
        0xc67178f2};
    uint32_t w[64], s[8];

    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) |
               ((uint32_t)p[4 * i + 2] << 8) | p[4 * i + 3];
    }
    for (int i = 16; i < 64; i++) {
        const uint32_t a = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const uint32_t b = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + a + w[i - 7] + b;
    }
    memcpy(s, state, sizeof s);
    for (int i = 0; i < 64; i++) {
        const uint32_t e = s[4], a = s[0];
        const uint32_t t1 = s[7] + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) +
                            ((e & s[5]) ^ (~e & s[6])) + k[i] + w[i];
        const uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) +
                            ((a & s[1]) ^ (a & s[2]) ^ (s[1] & s[2]));
        memmove(&s[1], &s[0], 7 * sizeof s[0]);
        s[4] += t1;
        s[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) {
        state[i] += s[i];
    }
}

void sha256_begin(sha256_t *c)
{
    static const uint32_t start[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                      0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(c->state, start, sizeof start);
    c->fill = 0;
    c->total = 0;
}

void sha256_add(sha256_t *c, const uint8_t *data, uint32_t len)
{
    c->total += len;
    if (c->fill != 0) {
        const uint32_t n = 64U - c->fill < len ? 64U - c->fill : len;
        memcpy(c->block + c->fill, data, n);
        c->fill += n;
        data += n;
        len -= n;
        if (c->fill < 64U) {
            return;
        }
        block(c->state, c->block);
        c->fill = 0;
    }
    for (; len >= 64U; len -= 64U, data += 64U) {
        block(c->state, data);
    }
    memcpy(c->block, data, len);
    c->fill = len;
}

void sha256_end(sha256_t *c, uint8_t out[SHA256_BYTES])
{
    /* The rest, a one bit, zeros and the length in bits make one or two more blocks. */
    uint8_t tail[128] = {0};
    const uint32_t rest = c->fill;
    const uint32_t end = rest < 56U ? 64U : 128U;
    memcpy(tail, c->block, rest);
    tail[rest] = 0x80;
    const uint64_t bits = c->total * 8U;
    for (int i = 0; i < 8; i++) {
        tail[end - 1U - (uint32_t)i] = (uint8_t)(bits >> (8 * i));
    }
    block(c->state, tail);
    if (end == 128U) {
        block(c->state, tail + 64);
    }
    for (int i = 0; i < 32; i++) {
        out[i] = (uint8_t)(c->state[i / 4] >> (24 - 8 * (i % 4)));
    }
}

void sha256(const uint8_t *data, uint32_t len, uint8_t out[SHA256_BYTES])
{
    sha256_t c;
    sha256_begin(&c);
    sha256_add(&c, data, len);
    sha256_end(&c, out);
}
