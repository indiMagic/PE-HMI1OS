/* Plays an Internet radio station: HTTP over a socket (https through the board's TLS, which the
 * Wi-Fi module does), the song titles (ICY) taken out of the stream, MP3 decoded with minimp3 (CC0,
 * third_party/minimp3), changed to the 48 kHz of the sound output and handed to it. Nothing here
 * waits: stream_service() does a little of each step every time it is called.
 * Adapted from the World Radio Pod of EmbrinOS (STM32 board), without its own TLS and filters. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "embrin/kgate.h"
#include "radio.h"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#include "minimp3.h"
#pragma GCC diagnostic pop

#define COMP_SIZE (256U * 1024U) /* data received, not yet decoded */
#define PCM_FRAMES 65536U        /* sound decoded, not yet taken by the sound output (a power of 2) */
#define PCM_MASK (PCM_FRAMES - 1U)
#define MIN_DECODE 6144U         /* the decoder looks for a few frames in a row */
#define START_FRAMES 48000U      /* sound to have ready before it starts (1 s) */
#define SPACE_FOR_FRAME 4000U    /* the most one decoded frame becomes at 48 kHz */

typedef enum { P_NONE, P_WAIT_NET, P_CONNECT, P_SEND, P_HEADERS, P_STREAM } phase_t;

static uint8_t *comp;
static uint32_t comp_head, comp_tail;
static int16_t *pcm;
static uint32_t pcm_head, pcm_tail; /* frames; they only grow */

static mp3dec_t decoder;
static mp3d_sample_t decoded[MINIMP3_MAX_SAMPLES_PER_FRAME];

static phase_t phase;
static st_state_t state;
static char status[64], title[96];
static int station = -1, sock = -1, volume = 80;
static char host[96], path[300];
static bool secure; /* https */
static uint16_t port;
static int redirects, retries;
static uint32_t phase_ms, data_ms;
static uint8_t header[2048];
static uint32_t header_len;
static char request[512];
static uint32_t request_len, request_sent;

static uint32_t meta_int, audio_left, meta_len, meta_got;
static bool in_meta, eof, audio_on;
static char meta[256 * 16 + 1];

static float resample_pos;
static int resample_last[2];

/* ---- State ---- */

static void set_status(const char *text) { snprintf(status, sizeof status, "%s", text); }

static void close_socket(void)
{
    if (sock >= 0) {
        (void)kg_sock(KG_SOCK_CLOSE, sock, 0, 0, 0);
        sock = -1;
    }
}

static void audio_stop(void)
{
    if (audio_on) {
        (void)kg_audio_stop();
        audio_on = false;
    }
}

static void fail(const char *why)
{
    close_socket();
    audio_stop();
    phase = P_NONE;
    state = ST_ERROR;
    set_status(why);
    (void)kg_log(why, (uint32_t)strlen(why));
}

st_state_t stream_state(void) { return state; }
int stream_station(void) { return station; }
const char *stream_text(void) { return status; }
const char *stream_title(void) { return title; }
uint32_t stream_buffer(void) { return (comp_head - comp_tail) * 100U / COMP_SIZE; }

void stream_volume(int percent)
{
    volume = percent < 0 ? 0 : percent > 100 ? 100 : percent;
    if (audio_on) {
        (void)kg_audio_volume((uint32_t)volume);
    }
}

bool stream_init(void *memory, uint32_t size)
{
    if (memory == NULL || size < STREAM_MEMORY) {
        return false;
    }
    comp = memory;
    pcm = (int16_t *)(void *)(comp + COMP_SIZE);
    return true;
}

void stream_stop(void)
{
    close_socket();
    audio_stop();
    phase = P_NONE;
    state = ST_IDLE;
    station = -1;
    title[0] = '\0';
    set_status("");
}

/* ---- Addresses ---- */

static bool starts_with_nocase(const char *text, const char *prefix)
{
    for (; *prefix != '\0'; text++, prefix++) {
        if (((*text) | 0x20) != ((*prefix) | 0x20)) {
            return false;
        }
    }
    return true;
}

/* Takes "http(s)://host[:port]/path" apart; false if it is not such an address. */
static bool set_url(const char *url)
{
    if (!starts_with_nocase(url, "http://") && !starts_with_nocase(url, "https://")) {
        return false;
    }
    const bool https = starts_with_nocase(url, "https://");
    const char *name = url + (https ? 8 : 7), *slash = strchr(name, '/'), *colon = strchr(name, ':');
    const bool has_port = colon != NULL && (slash == NULL || colon < slash);
    const char *end = has_port ? colon : slash != NULL ? slash : name + strlen(name);
    snprintf(host, sizeof host, "%.*s", (int)(end - name), name);
    port = has_port ? (uint16_t)atoi(colon + 1) : (https ? 443U : 80U);
    secure = https;
    snprintf(path, sizeof path, "%s", slash != NULL ? slash : "/");
    return host[0] != '\0' && port != 0U;
}

/* ---- Connecting ---- */

static void begin_connect(void)
{
    comp_head = comp_tail = 0;
    in_meta = false;
    eof = false;
    header_len = 0;
    sock = (int)kg_sock(secure ? KG_SOCK_OPEN_TLS : KG_SOCK_OPEN, 0, host, (uint32_t)strlen(host), port);
    if (sock < 0) {
        fail(secure ? "Could not start the secure connection" : "Could not start the connection");
        return;
    }
    phase = P_CONNECT;
    phase_ms = kg_time_ms();
    request_len = (uint32_t)snprintf(request, sizeof request,
                                     "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: EmbrinOS-Radio/1.0\r\n"
                                     "Icy-MetaData: 1\r\nAccept: */*\r\nConnection: close\r\n\r\n",
                                     path, host);
    request_sent = 0;
}

void stream_play(int index)
{
    if (index < 0 || index >= radio_station_count) {
        return;
    }
    stream_stop();
    station = index;
    if (!set_url(RADIO_TEXT(radio_stations[index].url))) {
        fail("The station's address is not usable");
        return;
    }
    redirects = retries = 0;
    pcm_head = pcm_tail = 0;
    resample_pos = 0.0f;
    resample_last[0] = resample_last[1] = 0;
    mp3dec_init(&decoder);
    state = ST_CONNECTING;
    set_status("Connecting...");
    if (kg_audio_start(KG_AUDIO_RATE) == 0) {
        audio_on = true;
        (void)kg_audio_pause(1); /* until enough sound is ready */
        (void)kg_audio_volume((uint32_t)volume);
    }
    phase = P_WAIT_NET;
    phase_ms = kg_time_ms();
}

/* Starts again at the same address after a break, a few times. */
static void reconnect(const char *why)
{
    if (retries >= 3) {
        fail(why);
        return;
    }
    retries++;
    (void)kg_log(why, (uint32_t)strlen(why)); /* the reason, in the board's log */
    close_socket();
    set_status("Reconnecting...");
    if (state == ST_PLAYING) {
        state = ST_BUFFERING;
    }
    begin_connect();
}

/* ---- Headers ---- */

/* The value of a header line, or NULL. "name" includes the colon. */
static const char *header_value(const char *h, const char *name)
{
    for (const char *p = h; *p != '\0'; p++) {
        if ((p == h || p[-1] == '\n') && starts_with_nocase(p, name)) {
            p += strlen(name);
            while (*p == ' ') {
                p++;
            }
            return p;
        }
    }
    return NULL;
}

static bool line_contains(const char *value, const char *word)
{
    for (const char *p = value; *p != '\0' && *p != '\r' && *p != '\n'; p++) {
        if (starts_with_nocase(p, word)) {
            return true;
        }
    }
    return false;
}

static void take_title(void)
{
    const char *p = strstr(meta, "StreamTitle='");
    uint32_t n = 0;

    if (p == NULL) {
        return;
    }
    for (p += 13; *p != '\0' && !(p[0] == '\'' && (p[1] == ';' || p[1] == '\0')) && n < sizeof title - 1U; p++) {
        title[n++] = (*p >= 32 && *p < 127) ? *p : '?';
    }
    title[n] = '\0';
}

/* Puts received bytes into the buffer, taking the song titles that are mixed in out of them. */
static void feed_bytes(const uint8_t *p, uint32_t n)
{
    while (n > 0) {
        if (meta_int == 0) {
            memcpy(comp + comp_head, p, n);
            comp_head += n;
            return;
        }
        if (in_meta) {
            uint32_t take = meta_len - meta_got;
            take = take > n ? n : take;
            memcpy(meta + meta_got, p, take);
            meta_got += take;
            p += take;
            n -= take;
            if (meta_got == meta_len) {
                meta[meta_len] = '\0';
                take_title();
                in_meta = false;
                audio_left = meta_int;
            }
        } else if (audio_left == 0) { /* the length of the titles, in sixteens */
            meta_len = (uint32_t)*p++ * 16U;
            n--;
            meta_got = 0;
            if (meta_len == 0) {
                audio_left = meta_int;
            } else {
                in_meta = true;
            }
        } else {
            const uint32_t take = audio_left > n ? n : audio_left;
            memcpy(comp + comp_head, p, take);
            comp_head += take;
            audio_left -= take;
            p += take;
            n -= take;
        }
    }
}

/* The header of the answer is complete in header[0..end). Starts the stream, or follows a redirect. */
static void answer(uint32_t end)
{
    char *h = (char *)header;
    h[end] = '\0';
    const char *space = strchr(h, ' ');
    const int code = space != NULL ? atoi(space + 1) : 0;

    if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
        const char *where = header_value(h, "location:");
        char url[300];
        uint32_t n = 0;
        if (where == NULL || redirects >= 5) {
            fail("Too many redirects");
            return;
        }
        for (; where[n] != '\0' && where[n] != '\r' && where[n] != '\n' && n < sizeof url - 1U; n++) {
            url[n] = where[n];
        }
        url[n] = '\0';
        redirects++;
        close_socket();
        if (url[0] == '/') {
            snprintf(path, sizeof path, "%s", url);
        } else if (!set_url(url)) {
            fail("Unusable redirect");
            return;
        }
        begin_connect();
        return;
    }
    if (code != 200) {
        char why[48];
        snprintf(why, sizeof why, "The station answered %d", code);
        fail(why);
        return;
    }
    const char *type = header_value(h, "content-type:");
    if (type != NULL && !line_contains(type, "mpeg") && !line_contains(type, "mp3") && !line_contains(type, "octet")) {
        fail("Not an MP3 station (AAC is not played)");
        return;
    }
    {
        char line[96];
        int n = 0;
        while (type != NULL && type[n] != '\0' && type[n] != '\r' && n < 40) {
            n++;
        }
        snprintf(line, sizeof line, "Station answered: type %.*s", n, type != NULL ? type : "");
        (void)kg_log(line, (uint32_t)strlen(line));
    }
    const char *interval = header_value(h, "icy-metaint:");
    meta_int = interval != NULL ? (uint32_t)atoi(interval) : 0U;
    audio_left = meta_int;
    in_meta = false;
    title[0] = '\0';
    feed_bytes(header + end + 4U, header_len - (end + 4U));
    phase = P_STREAM;
    state = ST_BUFFERING;
    set_status("Buffering...");
    data_ms = kg_time_ms();
}

static void read_header(void)
{
    uint8_t chunk[512];
    const int32_t n = kg_sock(KG_SOCK_RECV, sock, chunk, sizeof chunk, 0);

    if (n > 0) {
        const uint32_t take = header_len + (uint32_t)n > sizeof header ? (uint32_t)sizeof header - header_len : (uint32_t)n;
        memcpy(header + header_len, chunk, take);
        header_len += take;
        for (uint32_t i = 3; i < header_len; i++) {
            if (header[i - 3] == '\r' && header[i - 2] == '\n' && header[i - 1] == '\r' && header[i] == '\n') {
                answer(i - 3U);
                return;
            }
        }
        if (header_len == sizeof header) {
            fail("The station's answer is too long");
        }
    } else if (n < 0 || kg_sock(KG_SOCK_STATE, sock, 0, 0, 0) >= KG_SOCK_CLOSED) {
        reconnect("The station closed the connection");
    } else if (kg_time_ms() - phase_ms > 15000U) {
        reconnect("The station does not answer");
    }
}

/* ---- Sound ---- */

static uint32_t pcm_count(void) { return pcm_head - pcm_tail; }

/* Puts decoded sound into the sound queue at 48 kHz, by linear interpolation. */
static void push(const int16_t *in, int n, int channels, uint32_t hz)
{
    const float step = (float)hz / (float)KG_AUDIO_RATE;
    float p = resample_pos;

    while (p < (float)n) {
        const int i = (int)p;
        const float f = p - (float)i;
        float al, ar;
        if (i == 0) {
            al = (float)resample_last[0];
            ar = (float)resample_last[1];
        } else {
            al = (float)in[(i - 1) * channels];
            ar = channels == 2 ? (float)in[(i - 1) * 2 + 1] : al;
        }
        const float bl = (float)in[i * channels], br = channels == 2 ? (float)in[i * 2 + 1] : bl;
        const uint32_t at = (pcm_head & PCM_MASK) * 2U;
        pcm[at] = (int16_t)(al + (bl - al) * f);
        pcm[at + 1U] = (int16_t)(ar + (br - ar) * f);
        pcm_head++;
        p += step;
    }
    resample_pos = p - (float)n;
    resample_last[0] = in[(n - 1) * channels];
    resample_last[1] = channels == 2 ? in[(n - 1) * 2 + 1] : resample_last[0];
}

static void decode_some(void)
{
    for (int round = 0; round < 4; round++) {
        const uint32_t have = comp_head - comp_tail;
        if (PCM_FRAMES - pcm_count() < SPACE_FOR_FRAME || have == 0 || (have < MIN_DECODE && !eof)) {
            return;
        }
        mp3dec_frame_info_t info;
        const int samples = mp3dec_decode_frame(&decoder, comp + comp_tail, (int)(have > 16384U ? 16384U : have), decoded, &info);
        if (info.frame_bytes == 0) { /* no frame in what there is */
            comp_tail += eof ? have : have >= 16384U ? 1024U : 0U;
            return;
        }
        comp_tail += (uint32_t)info.frame_bytes;
        if (samples > 0 && info.hz >= 8000 && (info.channels == 1 || info.channels == 2)) {
            push(decoded, samples, info.channels, (uint32_t)info.hz);
        }
    }
}

static void feed_audio(void)
{
    while (audio_on && pcm_count() > 0) {
        const uint32_t at = pcm_tail & PCM_MASK;
        uint32_t run = PCM_FRAMES - at;
        run = run > pcm_count() ? pcm_count() : run;
        run = run > 512U ? 512U : run;
        const int32_t n = kg_audio_write(&pcm[at * 2U], run);
        if (n <= 0) {
            break;
        }
        pcm_tail += (uint32_t)n;
    }
}

/* ---- Keeping it going ---- */

static void receive(void)
{
    uint8_t chunk[1024];

    if (comp_tail > 0 && COMP_SIZE - comp_head < 2048U) { /* make room at the end */
        memmove(comp, comp + comp_tail, comp_head - comp_tail);
        comp_head -= comp_tail;
        comp_tail = 0;
    }
    for (int round = 0; round < 8 && !eof && COMP_SIZE - comp_head >= 1100U; round++) {
        const int32_t n = kg_sock(KG_SOCK_RECV, sock, chunk, sizeof chunk, 0);
        if (n > 0) {
            feed_bytes(chunk, (uint32_t)n);
            data_ms = kg_time_ms();
        } else {
            if (n < 0 || kg_sock(KG_SOCK_STATE, sock, 0, 0, 0) >= KG_SOCK_CLOSED) {
                eof = true;
            }
            break;
        }
    }
}

void stream_service(void)
{
    const uint32_t now = kg_time_ms();

    switch (phase) {
    case P_NONE:
        break;
    case P_WAIT_NET: {
        kg_net_t net;
        if (kg_net_status(&net) == 0 && net.state == KG_NET_READY) {
            begin_connect();
        } else if (now - phase_ms > 25000U) {
            fail("No network: join a Wi-Fi network in Settings");
        } else {
            set_status("Waiting for the network...");
        }
        break;
    }
    case P_CONNECT: {
        const int32_t s = kg_sock(KG_SOCK_STATE, sock, 0, 0, 0);
        if (s == KG_SOCK_CONNECTED) {
            phase = P_SEND;
        } else if (s >= KG_SOCK_CLOSED || s < 0) {
            reconnect(secure ? "The secure connection failed" : "Could not connect to the station");
        } else if (now - phase_ms > 30000U) {
            reconnect("The station does not answer");
        }
        break;
    }
    case P_SEND: {
        const uint32_t left = request_len - request_sent;
        const int32_t n = kg_sock(KG_SOCK_SEND, sock, request + request_sent, left > 1024U ? 1024U : left, 0);
        if (n < 0) {
            reconnect("Could not send the request");
        } else {
            request_sent += (uint32_t)n;
            if (request_sent == request_len) {
                phase = P_HEADERS;
                phase_ms = now;
                header_len = 0;
            }
        }
        break;
    }
    case P_HEADERS:
        read_header();
        break;
    case P_STREAM:
        receive();
        decode_some();
        feed_audio();
        if (state == ST_BUFFERING && (pcm_count() >= START_FRAMES || (eof && pcm_count() > 0))) {
            if (audio_on) {
                (void)kg_audio_pause(0);
            }
            state = ST_PLAYING;
            set_status("Live");
            retries = 0;
        } else if (state == ST_PLAYING && pcm_count() < 480U && comp_head - comp_tail < MIN_DECODE && !eof) {
            if (audio_on) {
                (void)kg_audio_pause(1);
            }
            state = ST_BUFFERING;
            set_status("Buffering...");
        }
        if (eof && comp_head - comp_tail < 64U && pcm_count() == 0) {
            reconnect("The station stopped");
        } else if ((int32_t)(now - data_ms) > 12000) {
            char line[96];
            snprintf(line, sizeof line, "Stalled: %lu bytes waiting, %lu frames of sound, playing %d",
                     (unsigned long)(comp_head - comp_tail), (unsigned long)pcm_count(), state == ST_PLAYING);
            (void)kg_log(line, (uint32_t)strlen(line));
            reconnect("The stream stalled");
        }
        break;
    }
}
