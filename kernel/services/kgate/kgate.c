#include "kgate.h"

#include <stdio.h>
#include <string.h>

#include "config.h"
#include "graphics.h"
#include "home.h"
#include "media.h"
#include "embrin/kgate.h"
#include "embrin/port.h"
#include "files.h"
#include "os.h"
#include "pod_image.h"

#define LOG_MAX 100U
#define TEXT_MAX 64U
#define SLEEP_MAX_MS 60000U

/* The kernel's pointer for [ptr, ptr + len) if the Pod owns it, else NULL (GATE-04). */
static const uint8_t *pod_ptr(const kgate_pod_t *pod, uint32_t ptr, uint32_t len)
{
    if (kpod_range_ok(ptr, len, (uint32_t)(uintptr_t)pod->ram, pod->ram_size)) {
        return pod->ram + (ptr - (uint32_t)(uintptr_t)pod->ram);
    }
    if (kpod_range_ok(ptr, len, (uint32_t)(uintptr_t)pod->frame, pod->frame_size)) {
        return pod->frame + (ptr - (uint32_t)(uintptr_t)pod->frame);
    }
    if (kpod_range_ok(ptr, len, (uint32_t)(uintptr_t)pod->big, *pod->big_open)) {
        return pod->big + (ptr - (uint32_t)(uintptr_t)pod->big);
    }
    if (kpod_range_ok(ptr, len, (uint32_t)(uintptr_t)pod->code, pod->code_size)) {
        return pod->code + (ptr - (uint32_t)(uintptr_t)pod->code);
    }
    return NULL;
}

static int32_t pod_log(const kgate_pod_t *pod, uint32_t ptr, uint32_t len)
{
    char line[160];
    const uint8_t *text = pod_ptr(pod, ptr, len);

    if (len > LOG_MAX || text == NULL) {
        return -1;
    }
    int n = snprintf(line, sizeof line - LOG_MAX, "[%s] ", pod->name);
    for (uint32_t i = 0; i < len; i++) {
        uint8_t c = text[i];
        line[n++] = (c >= 32 && c < 127) ? (char)c : '.';
    }
    line[n] = '\0';
    port_log(line);
    return 0;
}

static int32_t pod_draw(const kgate_pod_t *pod, uint32_t number, uint32_t ptr)
{
    kg_draw_t d;

    const uint8_t *arg = pod_ptr(pod, ptr, sizeof d);

    if (arg == NULL) {
        return -1;
    }
    memcpy(&d, arg, sizeof d);
    const gfx_rect_t area = home_pod_area();
    if (number == KG_CALL_FILL) {
        gfx_fill(area, (gfx_rect_t){area.x + d.x, area.y + d.y, d.w, d.h}, d.color);
        return 0;
    }
    const uint8_t *text = pod_ptr(pod, d.text, d.text_len);
    if (d.text_len > TEXT_MAX || text == NULL) {
        return -1;
    }
    gfx_text(area, area.x + d.x, area.y + d.y, (const char *)text, d.text_len, d.color, number == KG_CALL_TEXT ? 1 : 0);
    return 0;
}

static int32_t pod_blit(const kgate_pod_t *pod, uint32_t ptr)
{
    const uint8_t *arg = pod_ptr(pod, ptr, sizeof(kg_blit_t));
    kg_blit_t b;

    if (arg == NULL) {
        return -1;
    }
    memcpy(&b, arg, sizeof b);
    if (b.w <= 0 || b.w > 1024 || b.h <= 0 || b.h > 1024 || b.stride < b.w || b.stride > 2048 ||
        (b.pixels & 1U) != 0) {
        return -1;
    }
    /* Bounded above, so this cannot overflow. */
    uint32_t bytes = ((uint32_t)(b.h - 1) * b.stride + (uint32_t)b.w) * 2U;
    const uint8_t *pixels = pod_ptr(pod, b.pixels, bytes);
    if (pixels == NULL) {
        return -1;
    }
    const gfx_rect_t area = home_pod_area();
    gfx_blit(area, area.x + b.x, area.y + b.y, b.w, b.h, b.stride,
             (const uint16_t *)(const void *)pixels);
    return 0;
}

/* The kernel writes a sensor's structure into the Pod's RAM, nowhere else (GATE-04). */
static int32_t pod_sensor(const kgate_pod_t *pod, uint32_t id, uint32_t ptr)
{
    static const uint32_t sizes[] = {
        [KG_SENSOR_SOUND] = sizeof(kg_sound_t),
        [KG_SENSOR_CHIP] = sizeof(kg_chip_t),
        [KG_SENSOR_CONTROLS] = sizeof(kg_controls_t),
    };

    if (id >= sizeof sizes / sizeof sizes[0] || (ptr & 3U) != 0 ||
        !kpod_range_ok(ptr, sizes[id], (uint32_t)(uintptr_t)pod->ram, pod->ram_size)) {
        return -1;
    }
    return port_sensor_read(id, (void *)(uintptr_t)ptr) ? 0 : -1;
}

/* Checks a Pod's buffers, then passes the operation to the driver (GATE-04). */
static int32_t pod_io(const kgate_pod_t *pod, uint32_t ptr)
{
    const uint8_t *arg = pod_ptr(pod, ptr, sizeof(kg_io_t));
    kg_io_t r;

    if (arg == NULL) {
        return -1;
    }
    memcpy(&r, arg, sizeof r);
    const uint8_t *tx = NULL;
    uint8_t *rx = NULL;
    if (r.tx != 0) {
        tx = r.tx_len <= KG_IO_MAX ? pod_ptr(pod, r.tx, r.tx_len) : NULL;
        if (tx == NULL) {
            return -1;
        }
    }
    if (r.rx != 0) {
        /* The kernel writes here, so it must be the Pod's own RAM, never its code. */
        if (r.rx_len > KG_IO_MAX ||
            !kpod_range_ok(r.rx, r.rx_len, (uint32_t)(uintptr_t)pod->ram, pod->ram_size)) {
            return -1;
        }
        rx = (uint8_t *)pod->ram + (r.rx - (uint32_t)(uintptr_t)pod->ram);
    }
    return port_io(r.op, r.channel, r.arg, tx, tx != NULL ? r.tx_len : 0U, rx, r.rx_len);
}

/* What a file call reads or writes passes through here: the flash, where the Pod's constants
 * are, cannot be read while it is being written. */
static uint8_t file_data[KG_FILE_MAX];

static int32_t pod_file(const kgate_pod_t *pod, uint32_t ptr)
{
    const uint8_t *arg = pod_ptr(pod, ptr, sizeof(kg_file_t));
    char name[KG_FILE_NAME_MAX + 1U] = "";
    kg_file_t r;

    if (arg == NULL) {
        return KG_ERR_FILE;
    }
    memcpy(&r, arg, sizeof r);
    if (r.op != KG_FILE_LIST && r.op != KG_FILE_ROOM) {
        const uint8_t *given = r.name_len <= KG_FILE_NAME_MAX
                                   ? pod_ptr(pod, r.name, r.name_len) : NULL;
        if (given == NULL) {
            return KG_ERR_NAME;
        }
        memcpy(name, given, r.name_len);
        if (strlen(name) != r.name_len) {
            return KG_ERR_NAME;
        }
    }
    /* The kernel writes results only into the Pod's RAM (GATE-04). */
    const bool returns = r.op == KG_FILE_READ || r.op == KG_FILE_LIST;
    if (returns && (r.len > KG_FILE_MAX ||
                    !kpod_range_ok(r.buf, r.len, (uint32_t)(uintptr_t)pod->ram, pod->ram_size))) {
        return KG_ERR_FILE;
    }
    uint8_t *out = returns ? (uint8_t *)pod->ram + (r.buf - (uint32_t)(uintptr_t)pod->ram) : NULL;
    if (r.op == KG_FILE_WRITE || r.op == KG_FILE_SAVE) {
        const uint8_t *data = r.len <= KG_FILE_MAX ? pod_ptr(pod, r.buf, r.len) : NULL;
        if (data == NULL) {
            return KG_ERR_FILE;
        }
        memcpy(file_data, data, r.len);
    }
    switch (r.op) {
    case KG_FILE_READ: {
        const int32_t n = files_read(pod->name, name, r.offset, file_data, r.len);
        if (n > 0) {
            memcpy(out, file_data, (uint32_t)n);
        }
        return n;
    }
    case KG_FILE_WRITE:
        return files_write(pod->name, name, r.offset, file_data, r.len);
    case KG_FILE_SAVE:
        return files_save(pod->name, name, file_data, r.len);
    case KG_FILE_SIZE:
        return files_size(pod->name, name);
    case KG_FILE_REMOVE:
        return files_remove(pod->name, name);
    case KG_FILE_LIST: {
        char found[FILES_NAME_MAX + 1U];
        const int32_t n = files_list(pod->name, r.offset, found);
        if (n >= 0) {
            if (r.len <= (uint32_t)n) {
                return KG_ERR_FILE;
            }
            memcpy(out, found, (uint32_t)n + 1U);
        }
        return n;
    }
    case KG_FILE_ROOM:
        return files_room();
    default:
        return KG_ERR_FILE;
    }
}

/* Movie files on a card or drive. The kernel writes only into the Pod's own memory. */
static uint8_t *pod_out(const kgate_pod_t *pod, uint32_t ptr, uint32_t len)
{
    if (kpod_range_ok(ptr, len, (uint32_t)(uintptr_t)pod->ram, pod->ram_size) ||
        kpod_range_ok(ptr, len, (uint32_t)(uintptr_t)pod->big, *pod->big_open)) {
        return (uint8_t *)(uintptr_t)ptr;
    }
    return NULL;
}

static int32_t pod_media(const kgate_pod_t *pod, uint32_t ptr)
{
    const uint8_t *arg = pod_ptr(pod, ptr, sizeof(kg_media_t));
    kg_media_t r;

    if (arg == NULL) {
        return KG_ERR_MEDIA;
    }
    memcpy(&r, arg, sizeof r);
    switch (r.op) {
    case KG_MEDIA_OPEN:
        return media_open(r.index);
    case KG_MEDIA_NAME: {
        const char *name = media_name(r.index);
        const uint32_t n = name != NULL ? (uint32_t)strlen(name) : 0U;
        uint8_t *out = name != NULL && r.len > n ? pod_out(pod, r.buf, n + 1U) : NULL;
        if (out == NULL) {
            return KG_ERR_MEDIA;
        }
        memcpy(out, name, n + 1U);
        return (int32_t)n;
    }
    case KG_MEDIA_PLAY:
        return media_play(r.index);
    case KG_MEDIA_READ: {
        uint8_t *out = r.len <= KG_MEDIA_READ_MAX ? pod_out(pod, r.buf, r.len) : NULL;
        return out != NULL ? media_read(out, r.len) : KG_ERR_MEDIA;
    }
    case KG_MEDIA_SEEK:
        return media_seek(r.index);
    case KG_MEDIA_CLOSE:
        media_close();
        return 0;
    default:
        return KG_ERR_MEDIA;
    }
}

static int32_t pod_audio(const kgate_pod_t *pod, uint32_t ptr)
{
    const uint8_t *arg = pod_ptr(pod, ptr, sizeof(kg_audio_t));
    kg_audio_t r;

    if (arg == NULL) {
        return -1;
    }
    memcpy(&r, arg, sizeof r);
    switch (r.op) {
    case KG_AUDIO_START:
        return r.count == KG_AUDIO_RATE && port_audio_start() ? 0 : -1;
    case KG_AUDIO_WRITE: {
        const uint8_t *data = (r.buf & 1U) == 0 && r.count <= 0x10000U
                                  ? pod_ptr(pod, r.buf, r.count * 4U) : NULL;
        if (data == NULL) {
            return -1;
        }
        return (int32_t)port_audio_write((const int16_t *)(const void *)data, r.count);
    }
    case KG_AUDIO_PLAYED:
        return (int32_t)port_audio_played();
    case KG_AUDIO_PAUSE:
        port_audio_pause(r.count != 0);
        return 0;
    case KG_AUDIO_VOLUME:
        port_audio_volume(r.count > 100U ? 100U : r.count);
        return 0;
    case KG_AUDIO_STOP:
        port_audio_stop();
        return 0;
    default:
        return -1;
    }
}

/* A JPEG from the Pod, drawn inside the Pod's part of the screen. */
static int32_t pod_picture(const kgate_pod_t *pod, uint32_t ptr)
{
    const uint8_t *arg = pod_ptr(pod, ptr, sizeof(kg_picture_t));
    kg_picture_t r;

    if (arg == NULL) {
        return -1;
    }
    memcpy(&r, arg, sizeof r);
    const gfx_rect_t area = home_pod_area();
    const uint8_t *jpeg = r.len <= KG_MEDIA_READ_MAX ? pod_ptr(pod, r.data, r.len) : NULL;
    if (jpeg == NULL || r.x < 0 || r.y < 0 || r.x >= area.w || r.y >= area.h) {
        return -1;
    }
    const int32_t size = port_picture_decode(jpeg, r.len, (uint32_t)(area.x + r.x),
                                             (uint32_t)(area.y + r.y), (uint32_t)(area.w - r.x),
                                             (uint32_t)(area.h - r.y));
    if (size >= 0) {
        gfx_touched(area.y + r.y, size & 0xFFFF);
    }
    return size;
}

/* Ethernet status for the Pod; starts the driver the first time. */
static int32_t pod_net(const kgate_pod_t *pod, uint32_t ptr)
{
    kg_net_t *out = (kg_net_t *)(void *)(uintptr_t)ptr;
    port_net_t net;

    if (pod_ptr(pod, ptr, sizeof *out) == NULL || (ptr & 3U) != 0) {
        return -1;
    }
    if (!port_net_enabled()) {
        return KG_ERR_OFF;
    }
    if (!port_net_status(&net)) {
        return -1;
    }
    kg_net_t r = {net.state, net.speed_mbit, net.full ? 1U : 0U, {0}, net.unmanaged ? KG_NET_UNMANAGED : 0U, net.ip, net.mask,
                  net.gateway};
    memcpy(r.mac, net.mac, sizeof r.mac);
    memcpy(out, &r, sizeof r);
    return 0;
}

/* Sockets and the clock for the Pod. The Pod's buffer is checked, and data is copied through the
 * kernel so the network task never touches Pod memory. */
static int32_t pod_sock(const kgate_pod_t *pod, uint32_t ptr)
{
    static uint8_t chunk[1024];
    const uint8_t *arg = pod_ptr(pod, ptr, sizeof(kg_sock_t));
    kg_sock_t r;

    if (arg == NULL || (ptr & 3U) != 0) {
        return -1;
    }
    memcpy(&r, arg, sizeof r);
    if (r.op == KG_SOCK_TIME) {
        return (int32_t)port_net_time();
    }
    if (!port_net_enabled()) {
        return KG_ERR_OFF;
    }
    if (r.op > KG_SOCK_CLOSE && r.op != KG_SOCK_OPEN_TLS) {
        return -1;
    }
    port_net_t net;
    if (!port_net_status(&net)) { /* also starts the driver the first time */
        return -1;
    }
    if (r.op == KG_SOCK_OPEN || r.op == KG_SOCK_SEND || r.op == KG_SOCK_OPEN_TLS) {
        const uint8_t *data = r.len <= sizeof chunk ? pod_ptr(pod, r.buf, r.len) : NULL;
        if (data == NULL) {
            return -1;
        }
        memcpy(chunk, data, r.len);
        const uint32_t op = r.op == KG_SOCK_OPEN_TLS ? (uint32_t)PORT_SOCK_OPEN_TLS : r.op;
        return port_sock(op, r.handle, chunk, r.len, r.arg);
    }
    if (r.op == KG_SOCK_RECV) {
        uint32_t room = r.len < sizeof chunk ? r.len : (uint32_t)sizeof chunk;
        uint8_t *out = (uint8_t *)(uintptr_t)pod_ptr(pod, r.buf, room);
        if (out == NULL) {
            return -1;
        }
        const int32_t n = port_sock(r.op, r.handle, chunk, room, 0);
        if (n > 0) {
            memcpy(out, chunk, (uint32_t)n);
        }
        return n;
    }
    return port_sock(r.op, r.handle, NULL, 0, 0);
}

/* Wi-Fi for the Pod (since 0.12): scan and state for every Pod, join and forget for Settings only. */
_Static_assert(sizeof(kg_wifi_network_t) == sizeof(port_wifi_network_t), "Wi-Fi network records differ");
static int32_t pod_wifi(const kgate_pod_t *pod, uint32_t ptr)
{
    const kg_wifi_t *r = (const kg_wifi_t *)(const void *)pod_ptr(pod, ptr, sizeof *r);
    if (r == NULL || (ptr & 3U) != 0) {
        return -1;
    }
    const kg_wifi_t a = *r;
    const bool settings = strcmp(pod->name, "Settings") == 0;
    switch (a.op) {
    case KG_WIFI_SCAN:
        return port_wifi_scan() ? 0 : -1;
    case KG_WIFI_RESULTS: {
        enum { MAX = 16 };
        port_wifi_network_t list[MAX];
        const uint32_t room = a.len < MAX ? a.len : MAX;
        uint8_t *out = (uint8_t *)(uintptr_t)pod_ptr(pod, a.buf, room * sizeof list[0]);
        if (out == NULL) {
            return -1;
        }
        const int32_t n = port_wifi_results(list, room);
        if (n < 0) {
            return KG_WIFI_BUSY;
        }
        memcpy(out, list, (uint32_t)n * sizeof list[0]);
        return n;
    }
    case KG_WIFI_STATE: {
        kg_wifi_state_t *out = (kg_wifi_state_t *)(uintptr_t)pod_ptr(pod, a.buf, sizeof(kg_wifi_state_t));
        if (out == NULL || (a.buf & 3U) != 0) {
            return -1;
        }
        kg_wifi_state_t st;
        memset(&st, 0, sizeof st);
        st.state = port_wifi_state(st.ssid, &st.signal);
        memcpy(out, &st, sizeof st);
        return (int32_t)st.state;
    }
    case KG_WIFI_JOIN: {
        const kg_wifi_join_t *in = (const kg_wifi_join_t *)(const void *)pod_ptr(pod, a.buf, sizeof(kg_wifi_join_t));
        if (!settings || in == NULL) {
            return -1;
        }
        kg_wifi_join_t j = *in;
        j.ssid[sizeof j.ssid - 1U] = '\0';
        j.password[sizeof j.password - 1U] = '\0';
        if (j.ssid[0] == '\0' || strlen(j.ssid) > 32U || strlen(j.password) > 64U ||
            (j.password[0] != '\0' && strlen(j.password) < 8U)) {
            return -1;
        }
        return port_wifi_join(j.ssid, j.password) ? 0 : -1;
    }
    case KG_WIFI_FORGET:
        if (!settings) {
            return -1;
        }
        return port_wifi_join("", "") ? 0 : -1;
    default:
        return -1;
    }
}

/* Random bytes for the Pod, written only into memory the Pod owns. */
static int32_t pod_random(const kgate_pod_t *pod, uint32_t ptr, uint32_t len)
{
    uint8_t chunk[256];
    uint8_t *out = len <= sizeof chunk ? (uint8_t *)(uintptr_t)pod_ptr(pod, ptr, len) : NULL;

    if (out == NULL || len == 0 || !port_random(chunk, len)) {
        return -1;
    }
    memcpy(out, chunk, len);
    memset(chunk, 0, len);
    return 0;
}

/* embrin.cfg for the Pod (since 0.11). Every Pod may read; only the Settings Pod writes or restarts. */
static int32_t pod_config(const kgate_pod_t *pod, uint32_t ptr)
{
    const kg_config_t *r = (const kg_config_t *)(const void *)pod_ptr(pod, ptr, sizeof *r);
    static char text[CONFIG_TEXT_MAX + 1U];

    if (r == NULL || (ptr & 3U) != 0) {
        return -1;
    }
    const kg_config_t a = *r;
    const bool settings = strcmp(pod->name, "Settings") == 0;

    switch (a.op) {
    case KG_CFG_READ: {
        uint8_t *out = (uint8_t *)(uintptr_t)pod_ptr(pod, a.buf, a.len);
        if (out == NULL || a.len == 0) {
            return -1;
        }
        const uint32_t n = config_read(text, a.len < CONFIG_TEXT_MAX ? a.len : CONFIG_TEXT_MAX);
        memcpy(out, text, n);
        return (int32_t)n;
    }
    case KG_CFG_WRITE: {
        const uint8_t *in = pod_ptr(pod, a.buf, a.len);
        if (!settings) {
            return KG_ERR_OFF;
        }
        if (in == NULL || a.len > CONFIG_TEXT_MAX) {
            return -1;
        }
        memcpy(text, in, a.len);
        port_log(config_save(text, a.len) ? "Settings: embrin.cfg saved" : "Settings: embrin.cfg could not be saved");
        return 0;
    }
    case KG_CFG_RESTART:
        if (!settings) {
            return KG_ERR_OFF;
        }
        port_log("Settings: restarting");
        port_restart();
        return 0;
    case KG_CFG_DRIVER: {
        const port_driver_t *d = port_driver(a.arg);
        uint8_t *out = (uint8_t *)(uintptr_t)pod_ptr(pod, a.buf, a.len);
        if (d == NULL) {
            return -1;
        }
        if (out == NULL || a.len < strlen(d->name) + 1U) {
            return -1;
        }
        memcpy(out, d->name, strlen(d->name) + 1U);
        return d->default_on ? 1 : 0;
    }
    default:
        return -1;
    }
}

/* Hands the large memory to the Pod, wiped, the first time it asks (GATE-04, POD). */
static uint32_t pod_big_memory(const kgate_pod_t *pod, uint32_t size_ptr)
{
    if ((size_ptr & 3U) != 0 ||
        !kpod_range_ok(size_ptr, 4, (uint32_t)(uintptr_t)pod->ram, pod->ram_size)) {
        return 0;
    }
    if (*pod->big_open == 0 && pod->big_size != 0) {
        memset(pod->big, 0, pod->big_size);
        port_pod_big_open();
        *pod->big_open = pod->big_size;
    }
    *(uint32_t *)(uintptr_t)size_ptr = *pod->big_open;
    return *pod->big_open != 0 ? (uint32_t)(uintptr_t)pod->big : 0U;
}

kgate_action_t kgate_call(const kgate_pod_t *pod, uint32_t number, uint32_t a0, uint32_t a1,
                          uint32_t *result, uint32_t *sleep_ms)
{
    char line[96];

    *result = 0;
    switch (number) {
    case KG_CALL_VERSION:
        *result = ((uint32_t)KG_API_MAJOR << 16) | KG_API_MINOR;
        return KGATE_DONE;
    case KG_CALL_TIME_MS:
        *result = os_time_ms();
        return KGATE_DONE;
    case KG_CALL_SLEEP_MS:
        *sleep_ms = a0 > SLEEP_MAX_MS ? SLEEP_MAX_MS : a0;
        return KGATE_SLEEP;
    case KG_CALL_LOG:
        *result = (uint32_t)pod_log(pod, a0, a1);
        return KGATE_DONE;
    case KG_CALL_SCREEN_SIZE: {
        gfx_rect_t area = home_pod_area();
        *result = ((uint32_t)area.w << 16) | (uint32_t)area.h;
        return KGATE_DONE;
    }
    case KG_CALL_FILL:
    case KG_CALL_TEXT:
    case KG_CALL_TEXT_SMALL:
        *result = (uint32_t)pod_draw(pod, number, a0);
        return KGATE_DONE;
    case KG_CALL_BLIT:
        *result = (uint32_t)pod_blit(pod, a0);
        return KGATE_DONE;
    case KG_CALL_TOUCH:
        *result = *pod->touch;
        return KGATE_DONE;
    case KG_CALL_SENSOR:
        *result = (uint32_t)pod_sensor(pod, a0, a1);
        return KGATE_DONE;
    case KG_CALL_IO:
        *result = (uint32_t)pod_io(pod, a0);
        return KGATE_DONE;
    case KG_CALL_FILE:
        *result = (uint32_t)pod_file(pod, a0);
        return KGATE_DONE;
    case KG_CALL_BIG_MEMORY:
        *result = pod_big_memory(pod, a0);
        return KGATE_DONE;
    case KG_CALL_MEDIA:
        *result = (uint32_t)pod_media(pod, a0);
        return KGATE_DONE;
    case KG_CALL_AUDIO:
        *result = (uint32_t)pod_audio(pod, a0);
        return KGATE_DONE;
    case KG_CALL_PICTURE:
        *result = (uint32_t)pod_picture(pod, a0);
        return KGATE_DONE;
    case KG_CALL_NET:
        *result = (uint32_t)pod_net(pod, a0);
        return KGATE_DONE;
    case KG_CALL_SOCK:
        *result = (uint32_t)pod_sock(pod, a0);
        return KGATE_DONE;
    case KG_CALL_CONFIG:
        *result = (uint32_t)pod_config(pod, a0);
        return KGATE_DONE;
    case KG_CALL_WIFI:
        *result = (uint32_t)pod_wifi(pod, a0);
        return KGATE_DONE;
    case KG_CALL_RANDOM:
        *result = (uint32_t)pod_random(pod, a0, a1);
        return KGATE_DONE;
    case KG_CALL_SCREEN_FULL:
        home_set_full(a0 != 0, pod->name);
        *result = 0;
        return KGATE_DONE;
    case KG_CALL_EXIT:
        snprintf(line, sizeof line, "Pod '%s' exited with code %ld", pod->name, (long)(int32_t)a0);
        port_log(line);
        return KGATE_END;
    default:
        snprintf(line, sizeof line, "Pod '%s' stopped: unknown call %lu", pod->name,
                 (unsigned long)number);
        port_log(line);
        return KGATE_END;
    }
}
