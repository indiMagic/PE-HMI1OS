/* Host test: SHA-256 against published values, and a file signed by tools/kpod-sign.py.
 * python tests/test_kpod_sign.py --make build-dir   writes sign_vector.h, then
 * gcc -std=c11 -Ikernel/services/sign -Ithird_party/micro-ecc -Ibuild-dir tests/test_sign.c
 *     kernel/services/sign/sign.c kernel/services/sign/sha256.c third_party/micro-ecc/uECC.c
 *     -o test && ./test */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "sha256.h"
#include "sign.h"
#include "sign_vector.h" /* kpod_public_key and "file", signed on the PC */

static void expect(const char *text, const char *hex)
{
    uint8_t hash[SHA256_BYTES];
    char out[65];

    sha256((const uint8_t *)text, (uint32_t)strlen(text), hash);
    for (int i = 0; i < 32; i++) {
        snprintf(out + 2 * i, 3, "%02x", hash[i]);
    }
    assert(strcmp(out, hex) == 0);
}

static bool read_file(void *ctx, uint32_t pos, uint8_t *buf, uint32_t len)
{
    (void)ctx;
    if (pos + len > sizeof file) {
        return false;
    }
    memcpy(buf, file + pos, len);
    return true;
}

static uint32_t observed;

static void observe(void *ctx, uint32_t pos, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    (void)data;
    assert(pos == observed);
    observed += len;
}

int main(void)
{
    expect("", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    expect("abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    /* 56 bytes: the length no longer fits the first padding block. */
    expect("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
           "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    uint32_t size = 0;
    assert(kpod_verify(file, sizeof file, &size) == NULL && size == sizeof file - KPOD_SIGN_BYTES);
    file[10] ^= 1;
    assert(strcmp(kpod_verify(file, sizeof file, &size), "signature does not match") == 0);
    file[10] ^= 1;
    file[sizeof file - 1] ^= 1;
    assert(strcmp(kpod_verify(file, sizeof file, &size), "signature does not match") == 0);
    assert(strcmp(kpod_verify(file, sizeof file - KPOD_SIGN_BYTES, &size), "not signed") == 0);
    assert(strcmp(kpod_verify(file, 10, &size), "not signed") == 0);
    file[sizeof file - 1] ^= 1; /* undo the damage made above */
    /* in pieces: the same hash however the data is cut, and the same verdict */
    {
        uint8_t whole[SHA256_BYTES], parts[SHA256_BYTES], data[1000];
        sha256_t c;
        for (uint32_t i = 0; i < sizeof data; i++) {
            data[i] = (uint8_t)(i * 31U);
        }
        sha256(data, sizeof data, whole);
        for (uint32_t cut = 1; cut < 200; cut += 7) {
            sha256_begin(&c);
            for (uint32_t at = 0; at < sizeof data; at += cut) {
                sha256_add(&c, data + at, sizeof data - at < cut ? (uint32_t)sizeof data - at : cut);
            }
            sha256_end(&c, parts);
            assert(memcmp(whole, parts, sizeof whole) == 0);
        }
        static uint8_t buf[4096];
        assert(kpod_verify_stream(read_file, NULL, sizeof file, buf, sizeof buf, observe, NULL, &size) == NULL);
        assert(size == sizeof file - KPOD_SIGN_BYTES && observed == size);
        file[10] ^= 1;
        assert(strcmp(kpod_verify_stream(read_file, NULL, sizeof file, buf, sizeof buf, NULL, NULL, &size),
                      "signature does not match") == 0);
        file[10] ^= 1;
    }
    puts("sign: all tests passed");
    return 0;
}
