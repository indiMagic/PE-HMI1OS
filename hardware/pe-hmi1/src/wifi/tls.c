/* TLS 1.2 client (mbedTLS, third_party/mbedtls) over one of the Wi-Fi module's plain TCP sockets,
 * for https. The GT202's own TLS does not answer (firmware 3.0.8), so the S7G2 does it.
 * Only the "wifi" task calls these, for one connection at a time. mbedTLS gets one memory block,
 * taken from the heap when the first https connection opens.
 *
 * Not done yet, and said plainly: the server's certificate is not checked (no root certificates on
 * the board yet), and the random numbers are seeded from timing (the arrival of Wi-Fi packets
 * measured by the cycle counter, see wifi_entropy) because the chip's crypto engine is not
 * described in the public manual. The connection is encrypted but the server is not verified. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "board.h"
#include "cm4.h"
#include "tls.h"

#include <a_config.h>
#include <a_types.h>
#include <a_osapi.h>
#include <atheros_stack_offload.h>
#include <qcom_api.h>
#include <QCA400x.h>

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/memory_buffer_alloc.h"
#include "mbedtls/platform_time.h"
#include "mbedtls/ssl.h"

#define ARENA_SIZE (64U * 1024U)
#define HANDSHAKE_MS 20000U
#define NET_CONN_RESET (-0x0050)
#define NET_SEND_FAILED (-0x004E)

extern QCA400x_WiFi wifiDev;
extern uint32_t wifi_time(void);

static uint8_t *arena;
static bool ready_once; /* entropy and the random generator are set up */
static bool open_now;
static bool handshaking;
static int fd;
static mbedtls_ssl_context ssl;
static mbedtls_ssl_config conf;
static mbedtls_entropy_context entropy;
static mbedtls_ctr_drbg_context drbg;

long long tls_time(long long *t)
{
    const long long now = (long long)wifi_time();
    if (t != NULL) {
        *t = now;
    }
    return now;
}

mbedtls_ms_time_t mbedtls_ms_time(void) { return (mbedtls_ms_time_t)board_ms(); }

/* ---- Random numbers ---- */

static volatile uint32_t pool[8];
static volatile uint32_t pool_at;

void wifi_entropy(uint32_t sample)
{
    const uint32_t i = pool_at++ & 7U;
    pool[i] = (pool[i] << 7 | pool[i] >> 25) ^ sample ^ (pool_at * 0x9E3779B9U);
}

static int timing_source(void *unused, unsigned char *out, size_t len, size_t *olen)
{
    (void)unused;
    for (size_t i = 0; i < len; i++) {
        /* the pool (Wi-Fi interrupt timing), the cycle counter, and the jitter of a short sleep */
        const uint32_t before = DWT_CYCCNT;
        if ((i & 15U) == 0U) {
            vTaskDelay(1);
        }
        const uint32_t v = pool[i & 7U] ^ DWT_CYCCNT ^ (DWT_CYCCNT - before) * 0x85EBCA6BU;
        out[i] = (unsigned char)(v ^ v >> 8 ^ v >> 16 ^ v >> 24);
    }
    *olen = len;
    return 0;
}

/* ---- The socket under the TLS ---- */

static int bio_send(void *ctx, const unsigned char *buf, size_t len)
{
    (void)ctx;
    size_t n = len > 1400U ? 1400U : len; /* one TCP segment */
    uint8_t *out = custom_alloc((QOSAL_UINT32)n);
    if (out == NULL) {
        return MBEDTLS_ERR_SSL_WANT_WRITE;
    }
    memcpy(out, buf, n);
    const int sent = qcom_send(fd, (char *)out, (int)n, 0);
    custom_free(out);
    return sent > 0 ? sent : NET_SEND_FAILED;
}

static int bio_recv(void *ctx, unsigned char *buf, size_t len)
{
    (void)ctx;
    /* During the handshake it waits for the server; afterwards it only looks (the wifi task serves
     * the other sockets meanwhile). */
    const uint32_t start = board_ms();
    QOSAL_INT32 ready;
    for (;;) {
        ready = t_select(&wifiDev, (QOSAL_UINT32)fd, handshaking ? 50 : 1);
        if (ready != A_ERROR || !handshaking || board_ms() - start > HANDSHAKE_MS) {
            break;
        }
    }
    if (ready == A_SOCK_INVALID) {
        return NET_CONN_RESET;
    }
    if (ready != A_OK) {
        return handshaking ? MBEDTLS_ERR_SSL_TIMEOUT : MBEDTLS_ERR_SSL_WANT_READ;
    }
    void *data = NULL;
    const int got = qcom_recv(fd, (char **)&data, (int)len, 0);
    if (got > 0 && data != NULL) {
        memcpy(buf, data, (size_t)got);
    }
    if (data != NULL) {
        zero_copy_free(data);
    }
    return got > 0 ? got : got == 0 ? MBEDTLS_ERR_SSL_WANT_READ : NET_CONN_RESET;
}

/* ---- Sessions ---- */

static bool setup_once(void)
{
    if (ready_once) {
        return true;
    }
    arena = malloc(ARENA_SIZE);
    if (arena == NULL) {
        board_log("Wi-Fi: TLS: not enough memory");
        return false;
    }
    mbedtls_memory_buffer_alloc_init(arena, ARENA_SIZE);
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&drbg);
    mbedtls_entropy_add_source(&entropy, timing_source, NULL, 32, MBEDTLS_ENTROPY_SOURCE_STRONG);
    static const unsigned char personal[] = "EmbrinOS PE-HMI1 TLS";
    if (mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy, personal, sizeof personal) != 0) {
        board_log("Wi-Fi: TLS: the random generator did not start");
        return false;
    }
    ready_once = true;
    return true;
}

bool tls_busy(void) { return open_now; }

bool tls_open(const char *host, int socket_fd)
{
    if (open_now || !setup_once()) {
        return false;
    }
    fd = socket_fd;
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&conf);
    int r = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT);
    if (r == 0) {
        mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_NONE); /* no root certificates yet */
        mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
        r = mbedtls_ssl_setup(&ssl, &conf);
    }
    if (r == 0) {
        r = mbedtls_ssl_set_hostname(&ssl, host); /* SNI: shared servers pick the right site */
    }
    if (r != 0) {
        board_log("Wi-Fi: TLS: setup failed (-0x%04x)", (unsigned)-r);
        mbedtls_ssl_free(&ssl);
        mbedtls_ssl_config_free(&conf);
        return false;
    }
    mbedtls_ssl_set_bio(&ssl, NULL, bio_send, bio_recv, NULL);
    open_now = true;
    handshaking = true;
    const uint32_t t0 = board_ms();
    do {
        r = mbedtls_ssl_handshake(&ssl);
    } while ((r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) && board_ms() - t0 < HANDSHAKE_MS);
    handshaking = false;
    if (r != 0) {
        board_log("Wi-Fi: TLS handshake with %s failed (-0x%04x) after %lu ms", host, (unsigned)-r,
                  (unsigned long)(board_ms() - t0));
        tls_close();
        return false;
    }
    board_log("Wi-Fi: TLS with %s: %s, %lu ms", host, mbedtls_ssl_get_ciphersuite(&ssl),
              (unsigned long)(board_ms() - t0));
    return true;
}

int tls_write(const void *buf, uint32_t len)
{
    if (!open_now) {
        return -1;
    }
    const int r = mbedtls_ssl_write(&ssl, buf, len);
    if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) {
        return 0;
    }
    return r;
}

int tls_read(void *buf, uint32_t room)
{
    if (!open_now) {
        return -1;
    }
    const int r = mbedtls_ssl_read(&ssl, buf, room);
    if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) {
        return 0;
    }
    if (r == 0 || r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) {
        return -1; /* the server closed */
    }
    return r;
}

void tls_close(void)
{
    if (!open_now) {
        return;
    }
    (void)mbedtls_ssl_close_notify(&ssl);
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&conf);
    open_now = false;
}
