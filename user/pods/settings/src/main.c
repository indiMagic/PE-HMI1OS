/* Settings: Wi-Fi. Shows the networks in range, joins one (with a password typed on the screen
 * keyboard), shows the state as it changes (searching, connecting, getting an address, connected)
 * and forgets the network. The choice is joined at once and saved in embrin.cfg ([wifi] ssid and
 * password) so the board joins it again after a restart. Only this Pod may write embrin.cfg.
 * Drawn with the kernel's fill and text calls, so it reacts at once. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "embrin/kgate.h"

#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define PAPER RGB(236, 236, 240) /* Home's background; the Wi-Fi pictures are made on it */
#define CARD RGB(255, 255, 255)
#define INK RGB(28, 30, 36)
#define DIM RGB(120, 124, 136)
#define LINE RGB(214, 218, 228)
#define BLUE RGB(20, 132, 255)
#define GREEN RGB(36, 170, 90)
#define AMBER RGB(230, 150, 20)
#define RED RGB(220, 60, 50)
#define KEY RGB(250, 250, 252)
#define KEY_DARK RGB(196, 200, 212)

#define CHAR_W 12 /* about the width of one character of the kernel's large font */
#define MAX_NETS 16
#define ROWS 5
#define ROW_H 62
#define LIST_Y 74
#define CFG_MAX 4096

static int W, H;

/* The Wi-Fi pictures (tools/make-wifi-icons.py): off, searching, connecting, weak, medium, strong. */
#define ICON_W 52
#define ICON_H 44
extern const uint16_t wifi_icons[6][ICON_W * ICON_H];

/* ---- Drawing helpers ---- */

static void fill(int x, int y, int w, int h, uint16_t c) { (void)kg_fill_rect(x, y, w, h, c); }
static void text(int x, int y, const char *s, uint16_t c) { (void)kg_draw_text(x, y, s, (uint32_t)strlen(s), c); }
static void small(int x, int y, const char *s, uint16_t c) { (void)kg_draw_text_small(x, y, s, (uint32_t)strlen(s), c); }
static void text_center(int x, int y, int w, const char *s, uint16_t c)
{
    text(x + (w - (int)strlen(s) * CHAR_W) / 2, y, s, c);
}

static void button(int x, int y, int w, int h, const char *label, uint16_t bg, uint16_t fg)
{
    fill(x, y, w, h, bg);
    text_center(x, y + h / 2 - 10, w, label, fg);
}

static bool inside(int px, int py, int x, int y, int w, int h)
{
    return px >= x && px < x + w && py >= y && py < y + h;
}

/* Four bars, filled up to the signal. */
static void signal_bars(int x, int y, unsigned percent, uint16_t c)
{
    const unsigned lit = percent >= 75 ? 4 : percent >= 50 ? 3 : percent >= 25 ? 2 : percent > 0 ? 1 : 0;
    for (unsigned i = 0; i < 4; i++) {
        const int h = 8 + (int)i * 7;
        fill(x + (int)i * 9, y + 30 - h, 6, h, i < lit ? c : LINE);
    }
}

/* A small padlock: the network needs a password. */
static void padlock(int x, int y, uint16_t c)
{
    fill(x + 3, y, 10, 3, c);
    fill(x + 3, y, 3, 9, c);
    fill(x + 10, y, 3, 9, c);
    fill(x, y + 8, 16, 12, c);
}

/* ---- embrin.cfg ---- */

static char cfg[CFG_MAX + 1];
static char work[CFG_MAX + 200];

/* What one line is: 1 for "[section]", 2 for "key = value", 0 otherwise. "name" gets the section or
 * key, *comment the start of a comment after the value (a '#' inside double quotes is not one). */
static int line_kind(const char *a, const char *e, char *name, size_t room, const char **comment)
{
    *comment = NULL;
    while (a < e && (*a == ' ' || *a == '\t')) {
        a++;
    }
    if (a >= e || *a == '#') {
        return 0;
    }
    if (*a == '[') {
        const char *close = memchr(a, ']', (size_t)(e - a));
        if (close == NULL) {
            return 0;
        }
        size_t n = (size_t)(close - a - 1);
        n = n < room - 1 ? n : room - 1;
        memcpy(name, a + 1, n);
        name[n] = '\0';
        return 1;
    }
    const char *eq = memchr(a, '=', (size_t)(e - a));
    if (eq == NULL) {
        return 0;
    }
    const char *k = eq;
    while (k > a && (k[-1] == ' ' || k[-1] == '\t')) {
        k--;
    }
    size_t n = (size_t)(k - a);
    n = n < room - 1 ? n : room - 1;
    memcpy(name, a, n);
    name[n] = '\0';
    bool quoted = false;
    for (const char *v = eq + 1; v < e; v++) {
        if (*v == '"') {
            quoted = !quoted;
        } else if (*v == '#' && !quoted) {
            *comment = v;
            break;
        }
    }
    return 2;
}

static bool put(size_t *o, const char *s, size_t n)
{
    if (*o + n >= sizeof work) {
        return false;
    }
    memcpy(work + *o, s, n);
    *o += n;
    return true;
}

static bool put_pair(size_t *o, const char *key, const char *value, const char *comment, const char *end)
{
    char line[160];
    int n = snprintf(line, sizeof line, "%-8s = %s", key, value);
    if (comment != NULL && n < (int)sizeof line) {
        n += snprintf(line + n, sizeof line - (size_t)n, "    %.*s", (int)(end - comment), comment);
    }
    if (n >= (int)sizeof line) {
        return false;
    }
    return put(o, line, (size_t)n) && put(o, "\n", 1);
}

/* Sets "key" in "[section]", keeping every other line and the comment on that line; adds it if missing. */
static bool cfg_set(const char *section, const char *key, const char *value)
{
    char cur[24] = "", name[24];
    const char *p = cfg;
    size_t o = 0;
    bool in_section = false, seen = false, done = false;

    while (*p != '\0') {
        const char *nl = strchr(p, '\n');
        const char *e = nl != NULL ? nl : p + strlen(p);
        const char *next = nl != NULL ? nl + 1 : e;
        const char *comment = NULL;
        const int k = line_kind(p, e, name, sizeof name, &comment);
        if (k == 1) {
            if (in_section && !done) {
                if (!put_pair(&o, key, value, NULL, NULL)) {
                    return false;
                }
                done = true;
            }
            strcpy(cur, name);
            in_section = strcmp(cur, section) == 0;
            seen = seen || in_section;
        } else if (k == 2 && in_section && !done && strcmp(name, key) == 0) {
            const char *end = e > p && e[-1] == '\r' ? e - 1 : e;
            if (!put_pair(&o, key, value, comment, end)) {
                return false;
            }
            done = true;
            p = next;
            continue;
        }
        if (!put(&o, p, (size_t)(next - p)) || (nl == NULL && !put(&o, "\n", 1))) {
            return false;
        }
        p = next;
    }
    if (!done) {
        if (!seen) {
            char head[40];
            const int n = snprintf(head, sizeof head, "\n[%s]\n", section);
            if (!put(&o, head, (size_t)n)) {
                return false;
            }
        }
        if (!put_pair(&o, key, value, NULL, NULL)) {
            return false;
        }
    }
    work[o] = '\0';
    if (o > CFG_MAX) {
        return false;
    }
    memcpy(cfg, work, o + 1);
    return true;
}

/* Saves the network (empty: none) in embrin.cfg; true if it was written. */
static bool save_network(const char *ssid, const char *password)
{
    const int32_t n = kg_config(KG_CFG_READ, cfg, CFG_MAX, 0);
    if (n < 0) {
        return false;
    }
    cfg[n] = '\0';
    char a[40], b[72];
    snprintf(a, sizeof a, ssid[0] != '\0' ? "\"%s\"" : "%s", ssid);
    snprintf(b, sizeof b, password[0] != '\0' ? "\"%s\"" : "%s", password);
    if (!cfg_set("wifi", "ssid", a) || !cfg_set("wifi", "password", b)) {
        return false;
    }
    return kg_config(KG_CFG_WRITE, cfg, (uint32_t)strlen(cfg), 0) >= 0;
}

/* ---- State ---- */

static kg_wifi_network_t nets[MAX_NETS];
static int net_count;
static bool scanning;
static int page;
static kg_wifi_state_t now;
static char note[80];
static uint16_t note_color = DIM;

static void say(const char *s, uint16_t c)
{
    snprintf(note, sizeof note, "%s", s);
    note_color = c;
}

static void start_scan(void)
{
    scanning = kg_wifi(KG_WIFI_SCAN, NULL, 0) >= 0;
    if (!scanning) {
        say("No Wi-Fi on this board", RED);
    }
}

/* ---- The list screen ---- */

static void status_line(char *out, size_t room, uint16_t *c)
{
    switch (now.state) {
    case KG_WIFI_NO_MODULE:
        snprintf(out, room, "No Wi-Fi module answers");
        *c = RED;
        break;
    case KG_WIFI_OFF:
        snprintf(out, room, "Not connected: pick a network");
        *c = DIM;
        break;
    case KG_WIFI_SEARCHING:
        snprintf(out, room, "Searching for %s ...", now.ssid);
        *c = AMBER;
        break;
    case KG_WIFI_CONNECTING:
        snprintf(out, room, "Connecting to %s ...", now.ssid);
        *c = AMBER;
        break;
    case KG_WIFI_ADDRESS:
        snprintf(out, room, "Joined %s, getting an address ...", now.ssid);
        *c = AMBER;
        break;
    case KG_WIFI_CONNECTED:
        snprintf(out, room, "Connected to %s", now.ssid);
        *c = GREEN;
        break;
    default:
        snprintf(out, room, "Could not join %s - wrong password? Trying again", now.ssid);
        *c = RED;
        break;
    }
}

static int pages(void) { return net_count == 0 ? 1 : (net_count + ROWS - 1) / ROWS; }

static void draw_status(void)
{
    char line[96];
    uint16_t c;
    status_line(line, sizeof line, &c);
    fill(0, 0, W, 64, PAPER);
    int icon = 0;
    switch (now.state) {
    case KG_WIFI_SEARCHING:
        icon = 1;
        break;
    case KG_WIFI_CONNECTING:
    case KG_WIFI_ADDRESS:
        icon = 2;
        break;
    case KG_WIFI_CONNECTED:
        icon = now.signal < 35U ? 3 : now.signal < 65U ? 4 : 5;
        break;
    default:
        break;
    }
    (void)kg_blit(14, 10, ICON_W, ICON_H, wifi_icons[icon], ICON_W);
    text(80, 8, "Wi-Fi", INK);
    small(80, 40, line, c); /* the small font: the longest line ends before the buttons */
    button(W - 280, 12, 120, 44, scanning ? "Scanning" : "Scan", scanning ? KEY_DARK : BLUE, CARD);
    if (now.ssid[0] != '\0') {
        button(W - 150, 12, 130, 44, "Forget", RED, CARD);
    }
}

static void draw_list(void)
{
    fill(0, 64, W, H - 64, PAPER);
    if (net_count == 0) {
        text(20, LIST_Y + 20, scanning ? "Looking for networks ..." : "No networks found. Tap Scan.", DIM);
    }
    for (int r = 0; r < ROWS; r++) {
        const int i = page * ROWS + r;
        if (i >= net_count) {
            break;
        }
        const kg_wifi_network_t *n = &nets[i];
        const int y = LIST_Y + r * ROW_H;
        const bool mine = strcmp(n->ssid, now.ssid) == 0;
        fill(16, y, W - 32 - (pages() > 1 ? 80 : 0), ROW_H - 6, mine ? RGB(228, 240, 255) : CARD);
        if (mine) {
            fill(16, y, 6, ROW_H - 6, now.state == KG_WIFI_CONNECTED ? GREEN : AMBER);
        }
        text(36, y + 18, n->ssid, INK);
        const int right = W - 32 - (pages() > 1 ? 80 : 0);
        if (mine) {
            small(right - 220, y + 22, now.state == KG_WIFI_CONNECTED ? "Connected" : "Saved", now.state == KG_WIFI_CONNECTED ? GREEN : AMBER);
        }
        if (n->secure) {
            padlock(right - 110, y + 16, DIM);
        }
        signal_bars(right - 60, y + 12, n->signal, BLUE);
    }
    if (pages() > 1) {
        button(W - 92, LIST_Y, 76, 140, "Up", page > 0 ? BLUE : KEY_DARK, CARD);
        button(W - 92, LIST_Y + 150, 76, 140, "Down", page + 1 < pages() ? BLUE : KEY_DARK, CARD);
    }
    if (note[0] != '\0') {
        small(20, H - 24, note, note_color);
    }
}

/* ---- The password screen ---- */

#define KEY_W 76
#define KEY_H 54
#define KEY_GAP 4
#define KEYS_Y 126

static const char *const layers[3][4] = {
    {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm.@_"},
    {"!@#$%^&*()", "QWERTYUIOP", "ASDFGHJKL:", "ZXCVBNM,?/"},
    {"1234567890", "[]{}<>\\|~`", ";:'+=-_/^,", ".!?@#$%&* "},
};
static int layer;
static char typed[65];
static bool show;
static char joining[33];

static int key_x(int col) { return 4 + col * (KEY_W + KEY_GAP); }
static int key_y(int row) { return KEYS_Y + row * (KEY_H + KEY_GAP); }

static void draw_field(void)
{
    fill(20, 58, 600, 52, CARD);
    fill(20, 108, 600, 2, BLUE);
    char shown[70];
    const size_t n = strlen(typed);
    if (show) {
        snprintf(shown, sizeof shown, "%s", typed);
    } else {
        for (size_t i = 0; i < n; i++) {
            shown[i] = '*';
        }
        shown[n] = '\0';
    }
    const size_t fit = 46; /* what fits in the box; the end of a longer password stays in view */
    text(32, 70, n > fit ? shown + (n - fit) : shown, INK);
    char count[24];
    snprintf(count, sizeof count, "%u", (unsigned)n);
    fill(626, 58, 40, 52, PAPER);
    small(630, 76, count, n == 0 || n >= 8 ? DIM : RED);
    button(670, 58, 120, 52, show ? "Hide" : "Show", KEY_DARK, INK);
}

static void draw_keyboard(void)
{
    for (int r = 0; r < 4; r++) {
        const char *row = layers[layer][r];
        for (int c = 0; c < 10; c++) {
            char label[2] = {row[c], '\0'};
            button(key_x(c), key_y(r), KEY_W, KEY_H, row[c] == ' ' ? "spc" : label, KEY, INK);
        }
    }
    const int y = key_y(4);
    button(key_x(0), y, KEY_W, KEY_H, layer == 1 ? "abc" : "ABC", KEY_DARK, INK);
    button(key_x(1), y, KEY_W, KEY_H, layer == 2 ? "abc" : "#+=", KEY_DARK, INK);
    button(key_x(2), y, KEY_W * 3 + KEY_GAP * 2, KEY_H, "space", KEY, INK);
    button(key_x(5), y, KEY_W, KEY_H, "Del", KEY_DARK, INK);
    button(key_x(6), y, KEY_W * 2 + KEY_GAP, KEY_H, "Cancel", KEY_DARK, INK);
    button(key_x(8), y, KEY_W * 2 + KEY_GAP, KEY_H, "Join", strlen(typed) >= 8 ? BLUE : KEY_DARK, CARD);
}

static void draw_password(void)
{
    fill(0, 0, W, H, PAPER);
    char title[64];
    snprintf(title, sizeof title, "Password for %s", joining);
    text(20, 18, title, INK);
    draw_field();
    draw_keyboard();
}

/* ---- Actions ---- */

static void join(const char *ssid, const char *password)
{
    kg_wifi_join_t j;
    memset(&j, 0, sizeof j);
    snprintf(j.ssid, sizeof j.ssid, "%s", ssid);
    snprintf(j.password, sizeof j.password, "%s", password);
    if (kg_wifi(KG_WIFI_JOIN, &j, sizeof j) < 0) {
        say("The board refused that network", RED);
        return;
    }
    if (save_network(ssid, password)) {
        say("Saved: the board joins it again after a restart", DIM);
    } else {
        say("Joining, but embrin.cfg could not be saved", RED);
    }
}

static void forget(void)
{
    if (kg_wifi(KG_WIFI_FORGET, NULL, 0) < 0) {
        say("Could not leave the network", RED);
        return;
    }
    say(save_network("", "") ? "Network forgotten" : "Forgotten until restart: embrin.cfg not saved", DIM);
}

int pod_main(void)
{
    const uint32_t size = kg_screen_size();
    W = (int)(size >> 16);
    H = (int)(size & 0xFFFFU);
    bool typing = false, dirty = true;
    uint32_t seen = KG_TOUCH_PRESS(kg_touch()), last_state = 0;
    char last_status[96] = "";

    (void)kg_wifi(KG_WIFI_STATE, &now, sizeof now);
    start_scan();

    for (;;) {
        const uint32_t t_now = kg_time_ms();
        /* the state, twice a second */
        if (t_now - last_state >= 500U) {
            last_state = t_now;
            (void)kg_wifi(KG_WIFI_STATE, &now, sizeof now);
            char line[96];
            uint16_t c;
            status_line(line, sizeof line, &c);
            snprintf(line + strlen(line), sizeof line - strlen(line), "%u", (unsigned)now.signal / 25U);
            if (strcmp(line, last_status) != 0 && !typing) {
                strcpy(last_status, line);
                draw_status();
                draw_list(); /* the "Connected" mark moves with it */
            }
        }
        if (scanning) {
            const int32_t n = kg_wifi(KG_WIFI_RESULTS, nets, MAX_NETS);
            if (n != KG_WIFI_BUSY) {
                scanning = false;
                net_count = n > 0 ? (int)n : 0;
                page = 0;
                dirty = true;
            }
        }
        if (dirty) {
            dirty = false;
            if (typing) {
                draw_password();
            } else {
                draw_status();
                draw_list();
            }
        }

        const uint32_t t = kg_touch();
        if (!KG_TOUCH_DOWN(t) || KG_TOUCH_PRESS(t) == seen) {
            kg_sleep_ms(20);
            continue;
        }
        seen = KG_TOUCH_PRESS(t);
        const int x = KG_TOUCH_X(t), y = KG_TOUCH_Y(t);

        if (typing) {
            if (inside(x, y, 670, 58, 120, 52)) {
                show = !show;
                draw_field();
                continue;
            }
            for (int r = 0; r < 4; r++) {
                for (int c = 0; c < 10; c++) {
                    if (inside(x, y, key_x(c), key_y(r), KEY_W, KEY_H)) {
                        const size_t n = strlen(typed);
                        if (n < 63) {
                            typed[n] = layers[layer][r][c];
                            typed[n + 1] = '\0';
                        }
                        if (layer == 1) {
                            layer = 0; /* one capital, like a phone */
                            draw_keyboard();
                        }
                        draw_field();
                        button(key_x(8), key_y(4), KEY_W * 2 + KEY_GAP, KEY_H, "Join", strlen(typed) >= 8 ? BLUE : KEY_DARK, CARD);
                    }
                }
            }
            const int by = key_y(4);
            if (inside(x, y, key_x(0), by, KEY_W, KEY_H)) {
                layer = layer == 1 ? 0 : 1;
                draw_keyboard();
            } else if (inside(x, y, key_x(1), by, KEY_W, KEY_H)) {
                layer = layer == 2 ? 0 : 2;
                draw_keyboard();
            } else if (inside(x, y, key_x(2), by, KEY_W * 3 + KEY_GAP * 2, KEY_H)) {
                const size_t n = strlen(typed);
                if (n < 63) {
                    typed[n] = ' ';
                    typed[n + 1] = '\0';
                }
                draw_field();
            } else if (inside(x, y, key_x(5), by, KEY_W, KEY_H)) {
                const size_t n = strlen(typed);
                if (n > 0) {
                    typed[n - 1] = '\0';
                }
                draw_field();
                button(key_x(8), key_y(4), KEY_W * 2 + KEY_GAP, KEY_H, "Join", strlen(typed) >= 8 ? BLUE : KEY_DARK, CARD);
            } else if (inside(x, y, key_x(6), by, KEY_W * 2 + KEY_GAP, KEY_H)) {
                typing = false;
                dirty = true;
            } else if (inside(x, y, key_x(8), by, KEY_W * 2 + KEY_GAP, KEY_H) && strlen(typed) >= 8) {
                join(joining, typed);
                memset(typed, 0, sizeof typed);
                typing = false;
                dirty = true;
                last_state = 0;
            }
            continue;
        }

        /* the list screen */
        if (inside(x, y, W - 280, 12, 120, 44) && !scanning) {
            start_scan();
            dirty = true;
        } else if (now.ssid[0] != '\0' && inside(x, y, W - 150, 12, 130, 44)) {
            forget();
            last_state = 0;
            dirty = true;
        } else if (pages() > 1 && inside(x, y, W - 92, LIST_Y, 76, 140)) {
            if (page > 0) {
                page--;
                dirty = true;
            }
        } else if (pages() > 1 && inside(x, y, W - 92, LIST_Y + 150, 76, 140)) {
            if (page + 1 < pages()) {
                page++;
                dirty = true;
            }
        } else if (y >= LIST_Y && y < LIST_Y + ROWS * ROW_H) {
            const int i = page * ROWS + (y - LIST_Y) / ROW_H;
            if (i < net_count) {
                const kg_wifi_network_t *n = &nets[i];
                if (strchr(n->ssid, '"') != NULL) {
                    say("This network's name cannot be saved", RED);
                    dirty = true;
                } else if (strcmp(n->ssid, now.ssid) == 0 && now.state != KG_WIFI_FAILED) {
                    say(now.state == KG_WIFI_CONNECTED ? "Already connected to this network" : "Already joining this network", DIM);
                    dirty = true;
                } else if (!n->secure) {
                    join(n->ssid, "");
                    last_state = 0;
                    dirty = true;
                } else {
                    snprintf(joining, sizeof joining, "%s", n->ssid);
                    memset(typed, 0, sizeof typed);
                    layer = 0;
                    show = false;
                    typing = true;
                    dirty = true;
                }
            }
        }
    }
}
