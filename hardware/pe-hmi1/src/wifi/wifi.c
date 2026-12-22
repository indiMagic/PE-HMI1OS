/* Wi-Fi for the PE-HMI1: the GT202 module (Qualcomm QCA4002) on RSPI0, driven by Qualcomm's host
 * driver (third_party/qca400x). The module runs its own TCP/IP stack, DHCP, DNS, SNTP and TLS;
 * this file joins the network named in embrin.cfg and implements the driver interface's network
 * calls (port_net_*, port_sock) on top of it.
 *
 * Pins (board manual 8.3): power-down# P9_4 (output), interrupt# P0_1 (input), SPI in spi_rspi.c.
 *
 * Every port_sock call returns at once, as the driver interface asks: the work that waits for the
 * module (DNS, connect, TLS handshake, send, receive) is done by the "wifi" task, which moves data
 * between the module and a receive and a send ring for each socket. Nothing is allocated until the
 * first port_net_status: a board without a network configured spends no RAM on Wi-Fi. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "board.h"
#include "cm4.h"
#include "embrin/port.h"
#include "wifi.h"
#include "tls.h"

#include <a_config.h>
#include <a_types.h>
#include <a_osapi.h>
#include <atheros_stack_offload.h>
#include <atheros_wifi.h>
#include <atheros_wifi_api.h>
#include <qcom_api.h>
#include <QCA400x.h>

#define PIN_WIFI_PWDN PIN(9, 4)
#define PIN_WIFI_INT PIN(0, 1)

#define SOCKETS 3U          /* the module offers 4; DNS and SNTP run inside it */
#define RX_RING 8192U       /* per socket, a power of 2 */
#define TX_RING 2048U       /* per socket, a power of 2 */
#define HOST_MAX 64U
#define JOIN_TIMEOUT_MS 12000U
#define RETRY_MS 5000U
#define MAX_FOUND 16U
#define DHCP_TIMEOUT_MS 20000U

/* The QCA400x driver's device: its "MAC" interface reaches this through Custom_Api_GetDriverCxt. */
QCA400x_WiFi wifiDev;
extern void WiFi_QCA400x_Pin_INTR_cb(QCA400x_WiFi *pDev);
extern A_STATUS custom_qapi(QOSAL_UINT8 device_id, QOSAL_UINT32 cmd, QOSAL_VOID *param);

typedef enum { S_FREE, S_OPEN, S_CONNECTING, S_CONNECTED, S_CLOSED, S_FAILED, S_CLOSING } sock_state_t;

typedef struct {
    volatile sock_state_t state;
    volatile bool close_req; /* the Pod closed it, or ended: the wifi task frees it */
    bool tls;
    char host[HOST_MAX];
    uint16_t port;
    int fd;           /* the module's socket; 0 when none */
    bool tls_on;      /* the TLS of tls.c runs on this socket */
    uint8_t *rx, *tx; /* rings; heads and tails only grow */
    volatile uint32_t rx_head, rx_tail, tx_head, tx_tail;
    uint32_t rx_mark; /* rx_head at the last rate log */
} sock_t;

/* W_IDLE: running, no network chosen. W_SEARCHING: the chosen network was not in the last scan.
 * W_CONNECTING: joining (password check). W_ADDRESS: joined, DHCP. W_FAILED: the last try failed. */
typedef enum { W_OFF, W_STARTING, W_NO_MODULE, W_IDLE, W_SEARCHING, W_CONNECTING, W_ADDRESS, W_READY, W_FAILED } wifi_state_t;

static struct {
    char ssid[33];
    char password[65];
    bool configured;
    bool dhcp;
    uint32_t ip, mask, gateway, dns; /* static settings, first number in the lowest byte */
} cfg;

static volatile wifi_state_t state = W_OFF;
static volatile bool associated;
static volatile bool scan_requested, join_requested;
static char pending_ssid[33], pending_password[65];   /* the network asked for by port_wifi_join */
static port_wifi_network_t found[MAX_FOUND];
static volatile int32_t found_count = -1;              /* -1: no scan finished yet */
static volatile uint32_t signal_now;                   /* 0-100, while connected */
static uint8_t mac[6];
static uint32_t my_ip, my_mask, my_gateway; /* first number in the lowest byte */
static uint32_t time_base_s, time_base_ms;  /* network clock: seconds at board_ms() == time_base_ms */
static sock_t *socks;
static StaticTask_t task_tcb, poll_tcb;
static StackType_t *task_stack, *poll_stack;
static TaskHandle_t task;

/* ---- Pins (called by the QCA400x driver through QCA400x_HW.c's functions) ---- */

void WiFi_QCA400x_Pin_PWDN(bool pwdn)
{
    board_pins_begin();
    board_pin_output(PIN_WIFI_PWDN, pwdn); /* high: module runs; low: powered down */
    board_pins_end();
}

/* The module pulls its interrupt line low while it has something for the host. There is no
 * interrupt routing for it yet: this task looks at the line every millisecond and tells the
 * driver when it falls (the driver is set for edge-triggered interrupts). */
static void poll_interrupt(void *arg)
{
    (void)arg;
    bool was_low = false;
    uint32_t signalled = 0;
    for (;;) {
        const bool low = !board_pin_read(PIN_WIFI_INT);
        /* A new request from the module can come while the line is still low from the last one:
         * then there is no new edge. So while it stays low the driver is told again every 4 ms
         * (it reads the module's status each time; a needless call does no harm). */
        if (low && (!was_low || board_ms() - signalled >= 4U)) {
            if (!was_low) {
                wifi_entropy(DWT_CYCCNT); /* when packets arrive: timing for the random generator */
            }
            signalled = board_ms();
            WiFi_QCA400x_Pin_INTR_cb(&wifiDev);
        }
        was_low = low;
        vTaskDelay(1);
    }
}

/* ---- Helpers ---- */

/* Kernel addresses keep the first number in the lowest byte; the module's API keeps it in the
 * highest (a.b.c.d is a << 24 | ... | d). */
static uint32_t to_module(uint32_t a) { return __builtin_bswap32(a); }
static uint32_t from_module(uint32_t a) { return __builtin_bswap32(a); }

static bool dotted(const char *s, uint32_t *out) /* "a.b.c.d" into the module's order */
{
    unsigned a, b, c, d;
    char tail;
    if (sscanf(s, "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) != 4 || a > 255 || b > 255 || c > 255 || d > 255) {
        return false;
    }
    *out = (a << 24) | (b << 16) | (c << 8) | d;
    return true;
}

static void log_ip(const char *what, uint32_t kernel_ip)
{
    board_log("Wi-Fi: %s %lu.%lu.%lu.%lu", what, (unsigned long)(kernel_ip & 255U),
              (unsigned long)((kernel_ip >> 8) & 255U), (unsigned long)((kernel_ip >> 16) & 255U),
              (unsigned long)(kernel_ip >> 24));
}

/* The module calls this with 1 when it has associated with the access point, with 0x10
 * (PEER_FIRST_NODE_JOIN_EVENT) when the WPA2 handshake succeeded, i.e. the password was right, and
 * with 0 or INVALID_PROFILE when the link is gone. "associated" means usable: on a network with a
 * password only after the handshake. */
#define HANDSHAKE_DONE 0x10
static volatile bool assoc_seen;     /* event 1 came and no disconnect since */
static volatile uint32_t assoc_ms;   /* when the last event 1 came */
static void on_connect(int value, QOSAL_UINT8 dev, QOSAL_UINT8 *bssid, QOSAL_BOOL bss_conn)
{
    (void)dev;
    (void)bssid;
    (void)bss_conn;
    if (value != A_TRUE || !assoc_seen) { /* not every repeat of event 1 */
        board_log("Wi-Fi: event %d (%s)", value,
                  value == A_TRUE ? "associated" : value == HANDSHAKE_DONE ? "password accepted" : value == 0 ? "disconnected" : "other");
    }
    if (value == A_TRUE) {
        assoc_seen = true;
        assoc_ms = board_ms();
        associated = cfg.password[0] == '\0'; /* an open network has no handshake */
    } else if (value == HANDSHAKE_DONE) {
        associated = true;
    } else {
        associated = false;
        assoc_seen = false;
    }
}

/* ---- Joining ---- */

static bool module_start(void)
{
    if (ATHEROS_WIFI_IF.INIT(&wifiDev) != A_OK) {
        return false;
    }
    ATH_VERSION v;
    ATH_IOCTL_PARAM_STRUCT p = {.cmd_id = ATH_GET_VERSION, .data = &v, .length = sizeof v};
    if (custom_qapi(0, ATH_GET_VERSION, &p) == A_OK) {
        board_log("Wi-Fi: QCA4002 firmware %lu.%lu.%lu.%lu (target 0x%08lx, host driver %lu.%lu.%lu.%lu)",
                  (unsigned long)(v.wlan_ver >> 28), (unsigned long)((v.wlan_ver >> 24) & 15U),
                  (unsigned long)((v.wlan_ver >> 16) & 255U), (unsigned long)(v.wlan_ver & 0xFFFFU),
                  (unsigned long)v.target_ver, (unsigned long)(v.host_ver >> 28),
                  (unsigned long)((v.host_ver >> 24) & 15U), (unsigned long)((v.host_ver >> 16) & 255U),
                  (unsigned long)(v.host_ver & 0xFFFFU));
    }
    memcpy(mac, wifiDev.ADDRESS, sizeof mac);
    board_log("Wi-Fi: MAC %02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return true;
}

/* The module reports signal as dB above the noise floor; about 50 is excellent. */
static uint8_t signal_percent(unsigned rssi) { return (uint8_t)(rssi >= 50U ? 100U : rssi * 2U); }

/* Scans and keeps the named networks, each once (its strongest), strongest first. */
static void scan(bool log)
{
    QCOM_BSS_SCAN_INFO *list = NULL;
    QOSAL_INT16 count = 0;
    port_wifi_network_t got[MAX_FOUND];
    uint32_t n = 0;

    qcom_set_scan(0, NULL);
    if (qcom_get_scan(0, &list, &count) != A_OK || list == NULL) {
        count = 0;
    }
    for (int i = 0; i < count; i++) {
        const unsigned len = list[i].ssid_len < 32U ? list[i].ssid_len : 32U;
        if (len == 0U || list[i].ssid[0] == 0U) {
            continue; /* hidden network */
        }
        port_wifi_network_t w = {{0}, signal_percent(list[i].rssi), list[i].channel, list[i].security_enabled != 0U};
        memcpy(w.ssid, list[i].ssid, len);
        uint32_t j = 0;
        while (j < n && strcmp(got[j].ssid, w.ssid) != 0) {
            j++;
        }
        if (j < n) {
            if (w.signal > got[j].signal) {
                got[j] = w;
            }
        } else if (n < MAX_FOUND) {
            got[n++] = w;
        }
    }
    for (uint32_t i = 1; i < n; i++) { /* strongest first */
        for (uint32_t j = i; j > 0 && got[j].signal > got[j - 1].signal; j--) {
            const port_wifi_network_t t = got[j];
            got[j] = got[j - 1];
            got[j - 1] = t;
        }
    }
    taskENTER_CRITICAL();
    memcpy(found, got, sizeof got);
    found_count = (int32_t)n;
    taskEXIT_CRITICAL();
    if (log) {
        board_log("Wi-Fi: %lu networks in range", (unsigned long)n);
        for (uint32_t i = 0; i < n; i++) {
            board_log("Wi-Fi:   %-32s channel %u, signal %u%%%s", got[i].ssid, (unsigned)got[i].channel,
                      (unsigned)got[i].signal, got[i].secure ? ", password" : "");
        }
    }
}

static bool in_range(const char *ssid)
{
    for (int32_t i = 0; i < found_count; i++) {
        if (strcmp(found[i].ssid, ssid) == 0) {
            return true;
        }
    }
    return false;
}

static void sockets_drop(void);

/* A new network was asked for (or none: forget): leave the old one and take the new settings. */
static void take_join_request(void)
{
    taskENTER_CRITICAL();
    memcpy(cfg.ssid, pending_ssid, sizeof cfg.ssid);
    memcpy(cfg.password, pending_password, sizeof cfg.password);
    join_requested = false;
    taskEXIT_CRITICAL();
    cfg.configured = cfg.ssid[0] != '\0';
    sockets_drop();
    if (associated || state == W_READY || state == W_ADDRESS) {
        qcom_disconnect(0);
    }
    associated = false;
    my_ip = 0;
    signal_now = 0;
    board_log(cfg.configured ? "Wi-Fi: joining \"%s\" as asked in Settings" : "Wi-Fi: network forgotten%s",
              cfg.configured ? cfg.ssid : "");
}

static bool join(void)
{
    associated = false;
    qcom_set_connect_callback(0, (void *)on_connect);
    qcom_op_set_mode(0, QCOM_WLAN_DEV_MODE_STATION);
    /* The name first: the module makes the WPA2 key from the password and the name together
     * (custom_qcom_api.c: "must have already set SSID prior to this call"). */
    qcom_set_ssid(0, cfg.ssid);
    if (cfg.password[0] != '\0') {
        qcom_sec_set_auth_mode(0, WLAN_AUTH_WPA2_PSK);
        qcom_sec_set_encrypt_mode(0, WLAN_CRYPT_AES_CRYPT);
        if (qcom_sec_set_passphrase(0, cfg.password) != A_OK) {
            board_log("Wi-Fi: the module refused the password");
            return false;
        }
    } else {
        qcom_sec_set_auth_mode(0, WLAN_AUTH_NONE);
        qcom_sec_set_encrypt_mode(0, WLAN_CRYPT_NONE);
    }
    board_log("Wi-Fi: trying \"%s\" (password of %u characters)", cfg.ssid, (unsigned)strlen(cfg.password));
    if (qcom_commit(0) != A_OK) {
        board_log("Wi-Fi: joining \"%s\" was refused by the module", cfg.ssid);
        return false;
    }
    const uint32_t start = board_ms();
    assoc_seen = false;
    while (!associated && board_ms() - start < JOIN_TIMEOUT_MS && !join_requested) {
        vTaskDelay(100);
        /* If the firmware does not report the handshake, an association that stays up for 3 s
         * counts: with a wrong password the module re-associates every half second. */
        if (assoc_seen && board_ms() - assoc_ms > 3000U) {
            board_log("Wi-Fi: association held for 3 s; taking the password as accepted");
            associated = true;
        }
    }
    if (!associated) {
        /* Stop the module's own retries: while it keeps trying, its scans come back empty. */
        qcom_disconnect(0);
        board_log("Wi-Fi: \"%s\" did not accept the board (name or password wrong, or out of range)", cfg.ssid);
        return false;
    }
    board_log("Wi-Fi: joined \"%s\"", cfg.ssid);
    return true;
}

static bool get_address(void)
{
    QOSAL_UINT32 ip = 0, mask = 0, gw = 0;
    if (cfg.dhcp) {
        qcom_ipconfig(0, IPCFG_DHCP, &ip, &mask, &gw);
        const uint32_t start = board_ms();
        do {
            vTaskDelay(250);
            ip = 0;
            qcom_ipconfig(0, IPCFG_QUERY, &ip, &mask, &gw);
        } while (ip == 0 && board_ms() - start < DHCP_TIMEOUT_MS && associated);
    } else {
        ip = to_module(cfg.ip);
        mask = to_module(cfg.mask);
        gw = to_module(cfg.gateway);
        qcom_ipconfig(0, IPCFG_STATIC, &ip, &mask, &gw);
    }
    if (ip == 0) {
        board_log("Wi-Fi: no address from DHCP");
        return false;
    }
    my_ip = from_module(ip);
    my_mask = from_module(mask);
    my_gateway = from_module(gw);
    log_ip("address", my_ip);
    qcom_dnsc_enable(1);
    if (!cfg.dhcp && cfg.dns != 0U) {
        uint32_t d = to_module(cfg.dns);
        qcom_dnsc_add_server_address((QOSAL_UINT8 *)&d, ATH_AF_INET);
    }
    qcom_sntp_srvr_addr(0, "pool.ntp.org");
    qcom_enable_sntp_client(1);
    return true;
}

/* A check of the connection, written to the log: ping the router and a server on the Internet
 * (by number, then by name through DNS). */
static void check_connection(void)
{
    uint32_t t = board_ms();
    const bool router = qcom_ping(to_module(my_gateway), 32) == A_OK;
    board_log("Wi-Fi: ping router %s (%lu ms)", router ? "answered" : "no answer", (unsigned long)(board_ms() - t));
    t = board_ms();
    const bool net = qcom_ping((8U << 24) | (8U << 16) | (8U << 8) | 8U, 32) == A_OK;
    board_log("Wi-Fi: ping 8.8.8.8 %s (%lu ms)", net ? "answered" : "no answer", (unsigned long)(board_ms() - t));
    uint32_t ip = 0;
    t = board_ms();
    const bool dns = qcom_dnsc_get_host_by_name("example.com", (QOSAL_UINT32 *)&ip) == A_OK && ip != 0U;
    board_log("Wi-Fi: DNS example.com %s %lu.%lu.%lu.%lu (%lu ms)", dns ? "->" : "failed", (unsigned long)(ip >> 24),
              (unsigned long)((ip >> 16) & 255U), (unsigned long)((ip >> 8) & 255U), (unsigned long)(ip & 255U),
              (unsigned long)(board_ms() - t));
}

static void update_clock(void)
{
    tSntpTM t = {0};
    qcom_sntp_get_time_of_day(0, &t);
    if (t.tv_sec > 1600000000UL) { /* set (after 2020) */
        const bool first = time_base_s == 0U;
        time_base_s = t.tv_sec;
        time_base_ms = board_ms();
        if (first) {
            board_log("Wi-Fi: network clock set (%lu)", (unsigned long)t.tv_sec);
        }
    }
}

/* ---- Sockets (wifi task) ---- */

static uint32_t rx_used(const sock_t *s) { return s->rx_head - s->rx_tail; }
static uint32_t tx_used(const sock_t *s) { return s->tx_head - s->tx_tail; }

static void sock_release(sock_t *s)
{
    if (s->tls_on) {
        tls_close();
        s->tls_on = false;
    }
    if (s->fd > 0) {
        qcom_socket_close(s->fd);
        s->fd = 0;
    }
}

/* The network went away: every open socket fails. */
static void sockets_drop(void)
{
    for (uint32_t i = 0; socks != NULL && i < SOCKETS; i++) {
        sock_t *s = &socks[i];
        if (s->state != S_FREE) {
            sock_release(s);
            s->state = s->state == S_CLOSING ? S_FREE : S_FAILED;
        }
    }
}

static void sock_connect(sock_t *s)
{
    uint32_t ip = 0;
    if (!dotted(s->host, &ip)) {
        if (qcom_dnsc_get_host_by_name(s->host, (QOSAL_UINT32 *)&ip) != A_OK || ip == 0U) {
            board_log("Wi-Fi: no address for %s", s->host);
            s->state = S_FAILED;
            return;
        }
    }
    s->fd = qcom_socket(ATH_AF_INET, SOCK_STREAM_TYPE, 0);
    if (s->fd <= 0) {
        s->fd = 0;
        board_log("Wi-Fi: no socket free in the module");
        s->state = S_FAILED;
        return;
    }
    SOCKADDR_T a = {.sin_port = s->port, .sin_family = ATH_AF_INET, .sin_addr = ip};
    if (qcom_connect(s->fd, (struct sockaddr *)&a, sizeof a) != A_OK) {
        board_log("Wi-Fi: %s:%u did not answer", s->host, (unsigned)s->port);
        sock_release(s);
        s->state = S_FAILED;
        return;
    }
    if (s->tls && tls_busy()) {
        board_log("Wi-Fi: only one https connection at a time");
        sock_release(s);
        s->state = S_FAILED;
        return;
    }
    if (s->tls) {
        s->tls_on = tls_open(s->host, s->fd);
    }
    if (s->tls && !s->tls_on) {
        sock_release(s);
        s->state = S_FAILED;
        return;
    }
    board_log("Wi-Fi: connected to %s:%u%s", s->host, (unsigned)s->port, s->tls ? " (TLS)" : "");
    s->state = S_CONNECTED;
}

/* Moves what is waiting each way; true if anything moved. */
static bool sock_service(sock_t *s)
{
    bool moved = false;
    /* send */
    while (tx_used(s) > 0U) {
        const uint32_t at = s->tx_tail & (TX_RING - 1U);
        uint32_t n = tx_used(s);
        if (n > TX_RING - at) {
            n = TX_RING - at;
        }
        if (n > 1400U) {
            n = 1400U; /* one TCP segment */
        }
        /* The driver sends only from its own buffers (room for its header in front): copy into
         * one, send (this waits until it is out) and give it back. */
        int sent;
        if (s->tls_on) {
            sent = tls_write(s->tx + at, n); /* tls.c sends through the driver's buffers itself */
        } else {
            uint8_t *out = custom_alloc(n);
            if (out == NULL) {
                break;
            }
            memcpy(out, s->tx + at, n);
            sent = qcom_send(s->fd, (char *)out, (int)n, 0);
            custom_free(out);
        }
        if (sent <= 0) {
            break;
        }
        s->tx_tail += (uint32_t)sent;
        moved = true;
    }
    /* receive */
    uint32_t room = RX_RING - rx_used(s);
    if (room == 0U) {
        return moved;
    }
    if (s->tls_on) { /* tls.c looks at the socket itself and may have data waiting already */
        const uint32_t at = s->rx_head & (RX_RING - 1U);
        if (room > RX_RING - at) {
            room = RX_RING - at;
        }
        const int got = tls_read(s->rx + at, room);
        if (got > 0) {
            s->rx_head += (uint32_t)got;
            return true;
        }
        if (got < 0) {
            s->state = S_CLOSED;
            return true;
        }
        return moved;
    }
    const QOSAL_INT32 ready = t_select(&wifiDev, (QOSAL_UINT32)s->fd, 1);
    if (ready == A_SOCK_INVALID) {
        s->state = S_CLOSED; /* the other side closed; what was received stays readable */
        return true;
    }
    if (ready != A_OK) {
        return moved;
    }
    const uint32_t at = s->rx_head & (RX_RING - 1U);
    if (room > RX_RING - at) {
        room = RX_RING - at; /* to the end of the ring; the rest comes next time */
    }
    void *data = NULL;
    const int got = qcom_recv(s->fd, (char **)&data, (int)room, 0);
    if (got > 0 && data != NULL) {
        memcpy(s->rx + at, data, (uint32_t)got);
        s->rx_head += (uint32_t)got;
        moved = true;
    } else if (got < 0) {
        s->state = S_CLOSED;
        moved = true;
    }
    if (data != NULL) {
        zero_copy_free(data);
    }
    return moved;
}

static void wifi_task(void *arg)
{
    (void)arg;
    if (!module_start()) {
        board_log("Wi-Fi: the GT202 module does not answer on SPI");
        state = W_NO_MODULE;
        vTaskSuspend(NULL);
    }
    qcom_set_connect_callback(0, (void *)on_connect);
    scan(true);
    scan_requested = false;
    state = W_IDLE;
    uint32_t last_clock = 0, last_signal = 0, next_try = 0;
    for (;;) {
        if (join_requested) {
            take_join_request();
            next_try = 0;
            state = cfg.configured ? W_SEARCHING : W_IDLE;
        }
        if (scan_requested) {
            scan(false);
            scan_requested = false;
        }
        if (!cfg.configured) {
            state = W_IDLE;
            (void)ulTaskNotifyTake(pdTRUE, 200);
            continue;
        }
        if (state == W_READY && !associated) { /* the network went away */
            board_log("Wi-Fi: lost \"%s\"", cfg.ssid);
            sockets_drop();
            my_ip = 0;
            signal_now = 0;
            state = W_SEARCHING;
            next_try = board_ms() + 1000U;
        }
        if (state != W_READY) {
            if ((int32_t)(board_ms() - next_try) < 0) {
                (void)ulTaskNotifyTake(pdTRUE, 100); /* scans and new choices are still served */
                continue;
            }
            scan(false);
            const bool seen = in_range(cfg.ssid);
            state = seen ? W_CONNECTING : W_SEARCHING; /* a hidden network is tried all the same */
            if (!join()) {
                state = seen ? W_FAILED : W_SEARCHING;
                next_try = board_ms() + RETRY_MS;
                continue;
            }
            state = W_ADDRESS;
            if (!get_address()) {
                qcom_disconnect(0);
                associated = false;
                state = W_FAILED;
                next_try = board_ms() + RETRY_MS;
                continue;
            }
            state = W_READY;
            last_signal = 0;
            check_connection();
        }
        bool sockets_open = false;
        for (uint32_t i = 0; i < SOCKETS; i++) {
            sockets_open |= socks[i].state != S_FREE;
        }
        /* The signal is asked for only while no connection is open: during a stream the module's
         * answer can get lost, and the driver then waits for it without end. */
        if (!sockets_open && board_ms() - last_clock > (time_base_s == 0U ? 2000U : 3600000U)) {
            last_clock = board_ms();
            update_clock(); /* the same: not while a connection is open */
        }
        if (!sockets_open && board_ms() - last_signal > 5000U) {
            last_signal = board_ms();
            QOSAL_UINT8 rssi = 0;
            if (qcom_sta_get_rssi(0, &rssi) == A_OK) {
                signal_now = signal_percent(rssi);
            }
        }
        static uint32_t last_rate;
        if (board_ms() - last_rate >= 60000U) { /* how much each open socket received (log, once a minute) */
            last_rate = board_ms();
            for (uint32_t i = 0; i < SOCKETS; i++) {
                if (socks[i].state == S_CONNECTED) {
                    board_log("Wi-Fi: socket %lu: %lu bytes in the last minute, %lu waiting for the Pod", (unsigned long)i,
                              (unsigned long)(socks[i].rx_head - socks[i].rx_mark), (unsigned long)rx_used(&socks[i]));
                    socks[i].rx_mark = socks[i].rx_head;
                }
            }
        }
        bool busy = false;
        for (uint32_t i = 0; i < SOCKETS; i++) {
            sock_t *s = &socks[i];
            if (s->state != S_FREE && s->close_req) {
                sock_release(s);
                s->close_req = false;
                s->state = S_FREE;
                continue;
            }
            switch (s->state) {
            case S_OPEN:
                s->state = S_CONNECTING;
                sock_connect(s);
                busy = true;
                break;
            case S_CONNECTED:
                busy |= sock_service(s);
                break;
            case S_CLOSING:
                sock_release(s);
                s->state = S_FREE;
                break;
            default:
                break;
            }
        }
        if (!busy) {
            (void)ulTaskNotifyTake(pdTRUE, 5); /* port_sock wakes it sooner */
        }
    }
}

/* ---- Start ---- */

static bool wifi_start(void)
{
    if (state != W_OFF) {
        return true;
    }
    socks = calloc(SOCKETS, sizeof(sock_t));
    task_stack = malloc(12288); /* the TLS handshake needs room */
    poll_stack = malloc(1024);
    if (socks == NULL || task_stack == NULL || poll_stack == NULL) {
        board_log("Wi-Fi: not enough memory to start");
        return false;
    }
    for (uint32_t i = 0; i < SOCKETS; i++) {
        socks[i].rx = malloc(RX_RING);
        socks[i].tx = malloc(TX_RING);
        if (socks[i].rx == NULL || socks[i].tx == NULL) {
            board_log("Wi-Fi: not enough memory to start");
            return false;
        }
    }
    board_pins_begin();
    board_pin_input(PIN_WIFI_INT, true);
    board_pins_end();
    state = W_STARTING;
    board_log("Wi-Fi: starting the GT202 module");
    (void)xTaskCreateStatic(poll_interrupt, "wifi-int", 1024 / sizeof(StackType_t), NULL,
                            configMAX_PRIORITIES - 1U, poll_stack, &poll_tcb);
    task = xTaskCreateStatic(wifi_task, "wifi", 12288 / sizeof(StackType_t), NULL, 2, task_stack, &task_tcb);
    return true;
}

/* ---- Driver interface ---- */

void wifi_configure(const char *ssid, const char *password)
{
    memset(cfg.ssid, 0, sizeof cfg.ssid);
    memset(cfg.password, 0, sizeof cfg.password);
    strncpy(cfg.ssid, ssid != NULL ? ssid : "", sizeof cfg.ssid - 1U);
    strncpy(cfg.password, password != NULL ? password : "", sizeof cfg.password - 1U);
    cfg.configured = cfg.ssid[0] != '\0';
}

void wifi_configure_address(bool dhcp, uint32_t ip, uint32_t mask, uint32_t gateway, uint32_t dns)
{
    cfg.dhcp = dhcp;
    cfg.ip = ip;
    cfg.mask = mask;
    cfg.gateway = gateway;
    cfg.dns = dns;
}

bool wifi_enabled(void) { return cfg.configured; }

bool wifi_status(port_net_t *out)
{
    if (!cfg.configured || !wifi_start() || state == W_NO_MODULE) {
        return false;
    }
    memset(out, 0, sizeof *out);
    memcpy(out->mac, mac, sizeof mac);
    if (state == W_READY && associated) {
        out->state = PORT_NET_READY;
        out->ip = my_ip;
        out->mask = my_mask;
        out->gateway = my_gateway;
    } else {
        out->state = (state == W_ADDRESS && associated) ? PORT_NET_LINK : PORT_NET_NO_LINK;
    }
    if (out->state != PORT_NET_NO_LINK) {
        out->speed_mbit = 54;
        out->full = false;
    }
    return true;
}

uint32_t wifi_time(void)
{
    return time_base_s == 0U ? 0U : time_base_s + (board_ms() - time_base_ms) / 1000U;
}

int32_t wifi_sock(uint32_t op, int32_t handle, void *buf, uint32_t len, uint32_t arg)
{
    if (socks == NULL || state != W_READY) {
        if (op == PORT_SOCK_OPEN || op == WIFI_SOCK_OPEN_TLS) {
            board_log("Wi-Fi: open refused: not connected (state %d)", (int)state);
        }
        return PORT_SOCK_ERR;
    }
    if (op == PORT_SOCK_OPEN || op == WIFI_SOCK_OPEN_TLS) {
        if (buf == NULL || len == 0U || len >= HOST_MAX || arg == 0U || arg > 65535U) {
            board_log("Wi-Fi: open refused: host of %lu characters, port %lu", (unsigned long)len, (unsigned long)arg);
            return PORT_SOCK_ERR;
        }
        for (uint32_t i = 0; i < SOCKETS; i++) {
            sock_t *s = &socks[i];
            if (s->state == S_FREE && !s->close_req) {
                memcpy(s->host, buf, len);
                s->host[len] = '\0';
                s->port = (uint16_t)arg;
                s->tls = op == WIFI_SOCK_OPEN_TLS;
                s->rx_head = s->rx_tail = s->tx_head = s->tx_tail = s->rx_mark = 0;
                s->state = S_OPEN;
                xTaskNotifyGive(task);
                return (int32_t)i;
            }
        }
        board_log("Wi-Fi: open refused: all %u sockets in use (%d %d %d)", (unsigned)SOCKETS, (int)socks[0].state,
                  (int)socks[1].state, (int)socks[2].state);
        return PORT_SOCK_ERR;
    }
    if (handle < 0 || (uint32_t)handle >= SOCKETS) {
        return PORT_SOCK_ERR;
    }
    sock_t *s = &socks[handle];
    switch (op) {
    case PORT_SOCK_STATE:
        switch (s->state) {
        case S_OPEN:
        case S_CONNECTING:
            return PORT_SOCK_CONNECTING;
        case S_CONNECTED:
            return PORT_SOCK_CONNECTED;
        case S_CLOSED:
            return PORT_SOCK_CLOSED;
        default:
            return PORT_SOCK_FAILED;
        }
    case PORT_SOCK_SEND: {
        if (s->state != S_CONNECTED || buf == NULL) {
            return s->state == S_CONNECTING || s->state == S_OPEN ? 0 : PORT_SOCK_ERR;
        }
        uint32_t n = TX_RING - tx_used(s);
        if (n > len) {
            n = len;
        }
        for (uint32_t i = 0; i < n; i++) {
            s->tx[(s->tx_head + i) & (TX_RING - 1U)] = ((const uint8_t *)buf)[i];
        }
        __asm volatile("dmb" ::: "memory");
        s->tx_head += n;
        xTaskNotifyGive(task);
        return (int32_t)n;
    }
    case PORT_SOCK_RECV: {
        if (buf == NULL) {
            return PORT_SOCK_ERR;
        }
        uint32_t n = rx_used(s);
        if (n > len) {
            n = len;
        }
        for (uint32_t i = 0; i < n; i++) {
            ((uint8_t *)buf)[i] = s->rx[(s->rx_tail + i) & (RX_RING - 1U)];
        }
        __asm volatile("dmb" ::: "memory");
        s->rx_tail += n;
        if (n == 0U && (s->state == S_FAILED)) {
            return PORT_SOCK_ERR;
        }
        return (int32_t)n;
    }
    case PORT_SOCK_CLOSE:
        if (s->state != S_FREE) {
            s->close_req = true;
            xTaskNotifyGive(task);
        }
        return 0;
    default:
        return PORT_SOCK_ERR;
    }
}

/* ---- Wi-Fi settings (port_wifi_*) ---- */

bool wifi_scan_start(void)
{
    if (!wifi_start() || state == W_NO_MODULE) {
        return false;
    }
    found_count = -1;
    scan_requested = true;
    if (task != NULL) {
        xTaskNotifyGive(task);
    }
    return true;
}

int32_t wifi_results(port_wifi_network_t *out, uint32_t max)
{
    if (scan_requested || found_count < 0) {
        return -1;
    }
    taskENTER_CRITICAL();
    uint32_t n = (uint32_t)found_count < max ? (uint32_t)found_count : max;
    memcpy(out, found, n * sizeof *out);
    taskEXIT_CRITICAL();
    return (int32_t)n;
}

bool wifi_join(const char *ssid, const char *password)
{
    if (ssid == NULL || strlen(ssid) > 32U || (password != NULL && strlen(password) > 64U)) {
        return false;
    }
    taskENTER_CRITICAL();
    memset(pending_ssid, 0, sizeof pending_ssid);
    memset(pending_password, 0, sizeof pending_password);
    memcpy(pending_ssid, ssid, strlen(ssid));
    if (password != NULL) {
        memcpy(pending_password, password, strlen(password));
    }
    join_requested = true;
    taskEXIT_CRITICAL();
    cfg.configured = ssid[0] != '\0'; /* Home shows the network symbol at once */
    if (!wifi_start() || state == W_NO_MODULE) {
        return false;
    }
    if (task != NULL) {
        xTaskNotifyGive(task);
    }
    return true;
}

uint32_t wifi_state(char *ssid, uint32_t *signal)
{
    strcpy(ssid, join_requested ? pending_ssid : cfg.ssid);
    *signal = state == W_READY ? signal_now : 0U;
    if (join_requested) {
        return ssid[0] == '\0' ? PORT_WIFI_OFF : PORT_WIFI_SEARCHING;
    }
    switch (state) {
    case W_NO_MODULE:
        return PORT_WIFI_NO_MODULE;
    case W_OFF:
    case W_STARTING:
        return cfg.configured ? PORT_WIFI_SEARCHING : PORT_WIFI_OFF;
    case W_IDLE:
        return PORT_WIFI_OFF;
    case W_SEARCHING:
        return PORT_WIFI_SEARCHING;
    case W_CONNECTING:
        return PORT_WIFI_CONNECTING;
    case W_ADDRESS:
        return PORT_WIFI_ADDRESS;
    case W_READY:
        return associated ? PORT_WIFI_CONNECTED : PORT_WIFI_SEARCHING;
    default:
        return PORT_WIFI_FAILED;
    }
}

/* A Pod ended (or one starts): every socket it left open is closed. The Wi-Fi link stays up. */
void wifi_close_all(void)
{
    if (socks == NULL) {
        return;
    }
    for (uint32_t i = 0; i < SOCKETS; i++) {
        if (socks[i].state != S_FREE) {
            socks[i].close_req = true;
        }
    }
    if (task != NULL) {
        xTaskNotifyGive(task);
    }
}
