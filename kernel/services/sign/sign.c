#include "sign.h"

#include <string.h>

#include "sha256.h"
#include "uECC.h"

const char *kpod_verify(const uint8_t *file, uint32_t file_size, uint32_t *signed_size)
{
    uint8_t hash[SHA256_BYTES], signature[64];
    uint32_t magic;

    if (file_size <= KPOD_SIGN_BYTES) {
        return "not signed";
    }
    const uint32_t size = file_size - KPOD_SIGN_BYTES;
    memcpy(&magic, file + size, sizeof magic);
    if (magic != KPOD_SIGN_MAGIC) {
        return "not signed";
    }
    memcpy(signature, file + size + sizeof magic, sizeof signature);
    sha256(file, size, hash);
    if (!uECC_verify(kpod_public_key, hash, sizeof hash, signature, uECC_secp256r1())) {
        return "signature does not match";
    }
    *signed_size = size;
    return NULL;
}

const char *kpod_verify_stream(kpod_read_fn read, void *ctx, uint32_t file_size, uint8_t *buf,
                               uint32_t buf_size, kpod_observe_fn observe, void *observe_ctx,
                               uint32_t *signed_size)
{
    uint8_t hash[SHA256_BYTES], signature[64];
    uint32_t magic;
    sha256_t sum;

    if (file_size <= KPOD_SIGN_BYTES || buf_size < 4096U || (buf_size & 3U) != 0) {
        return "not signed";
    }
    const uint32_t size = file_size - KPOD_SIGN_BYTES;
    if (!read(ctx, size, buf, KPOD_SIGN_BYTES)) {
        return "cannot be read";
    }
    memcpy(&magic, buf, sizeof magic);
    if (magic != KPOD_SIGN_MAGIC) {
        return "not signed";
    }
    memcpy(signature, buf + sizeof magic, sizeof signature);
    sha256_begin(&sum);
    for (uint32_t at = 0; at < size;) {
        const uint32_t n = size - at < buf_size ? size - at : buf_size;
        if (!read(ctx, at, buf, n)) {
            return "cannot be read";
        }
        sha256_add(&sum, buf, n);
        if (observe != NULL) {
            observe(observe_ctx, at, buf, n);
        }
        at += n;
    }
    sha256_end(&sum, hash);
    if (!uECC_verify(kpod_public_key, hash, sizeof hash, signature, uECC_secp256r1())) {
        return "signature does not match";
    }
    *signed_size = size;
    return NULL;
}
