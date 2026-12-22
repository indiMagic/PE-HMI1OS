/* A small byte-oriented LZ coder in the LZ4 block layout, for the station text and the map: tools/make-radio-stations.py
 * compresses, the Pod decompresses. Own code (from the EmbrinOS Radio Pod), no library. */
#ifndef RADIO_LZ_H
#define RADIO_LZ_H

#include <stdint.h>
#include <string.h>

/* Unpacks "n" bytes of a block into "dst" (room for "max" bytes). Returns the bytes written, or 0 on bad data. */
static inline uint32_t lz_decode(const uint8_t *src, uint32_t n, uint8_t *dst, uint32_t max)
{
    const uint8_t *end = src + n;
    uint8_t *out = dst, *limit = dst + max;

    while (src < end) {
        const uint8_t token = *src++;
        uint32_t literals = token >> 4;
        if (literals == 15) {
            uint8_t more;
            do {
                if (src >= end) {
                    return 0;
                }
                more = *src++;
                literals += more;
            } while (more == 255);
        }
        if (src + literals > end || out + literals > limit) {
            return 0;
        }
        memcpy(out, src, literals);
        out += literals;
        src += literals;
        if (src >= end) {
            break; /* the last sequence has literals only */
        }
        if (src + 2 > end) {
            return 0;
        }
        const uint32_t offset = (uint32_t)src[0] | ((uint32_t)src[1] << 8);
        src += 2;
        uint32_t match = (token & 15U) + 4U;
        if ((token & 15U) == 15U) {
            uint8_t more;
            do {
                if (src >= end) {
                    return 0;
                }
                more = *src++;
                match += more;
            } while (more == 255);
        }
        if (offset == 0 || offset > (uint32_t)(out - dst) || out + match > limit) {
            return 0;
        }
        const uint8_t *from = out - offset;
        if (offset >= match) {
            memcpy(out, from, match);
            out += match;
        } else { /* the match overlaps what it writes: a repeating pattern */
            for (uint32_t i = 0; i < match; i++) {
                *out++ = *from++;
            }
        }
    }
    return (uint32_t)(out - dst);
}

#endif
