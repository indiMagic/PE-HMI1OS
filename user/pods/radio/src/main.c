/* World Radio (light): pick a region, a country and a station; it plays over Wi-Fi.
 * Region tabs at the top, countries on the left, the country's stations on the right, and the
 * station that plays at the bottom with its song title, Stop and the volume. Drawn with the
 * kernel's fill and text calls; the player runs between touches (stream.c). */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "embrin/kgate.h"
#include "radio.h"

#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define BG RGB(18, 20, 26)
#define PANEL RGB(30, 33, 42)
#define ROW RGB(40, 44, 56)
#define ROW_ON RGB(26, 72, 140)
#define INK RGB(236, 240, 248)
#define DIM RGB(140, 148, 166)
#define ACCENT RGB(255, 138, 0)
#define GREEN RGB(52, 211, 120)
#define AMBER RGB(255, 196, 64)
#define RED RGB(255, 96, 88)

#define BIG_W 12   /* about one character of the large font */
#define SMALL_W 8  /* and of the small one */

/* Layout (the Pod's area is 800 x 432) */
#define TAB_H 40
#define LIST_Y 46
#define C_X 8
#define C_W 250
#define C_ROW 40
#define C_ROWS 6
#define S_X 266
#define S_W 526
#define S_ROW 48
#define S_ROWS 5
#define PAGE_Y 292
#define PAGE_H 50
#define BAR_Y 350

static int W, H;

static void fill(int x, int y, int w, int h, uint16_t c) { (void)kg_fill_rect(x, y, w, h, c); }
static void big(int x, int y, const char *s, uint16_t c) { (void)kg_draw_text(x, y, s, (uint32_t)strlen(s), c); }
static void small(int x, int y, const char *s, uint16_t c) { (void)kg_draw_text_small(x, y, s, (uint32_t)strlen(s), c); }

/* Text in a box "w" wide: the large font if it fits, else the small one, else the small one up to
 * what fits (very long names only). */
static void fit(int x, int y, int w, const char *s, uint16_t c)
{
    const int n = (int)strlen(s);
    if (n * BIG_W <= w) {
        big(x, y, s, c);
    } else if (n * SMALL_W <= w) {
        small(x, y + 4, s, c);
    } else {
        (void)kg_draw_text_small(x, y + 4, s, (uint32_t)(w / SMALL_W), c);
    }
}

static void button(int x, int y, int w, int h, const char *label, uint16_t bg, uint16_t fg)
{
    fill(x, y, w, h, bg);
    big(x + (w - (int)strlen(label) * BIG_W) / 2, y + h / 2 - 11, label, fg);
}

static bool inside(int px, int py, int x, int y, int w, int h) { return px >= x && px < x + w && py >= y && py < y + h; }

/* ---- What is shown ---- */

static int region;           /* tab */
static int countries[64];    /* of the region */
static int country_n;
static int country_page;
static int country = -1;     /* chosen */
static int station_page;
static int volume = 80;

static void pick_region(int r)
{
    region = r;
    country_n = 0;
    for (int i = 0; i < radio_country_count && country_n < (int)(sizeof countries / sizeof countries[0]); i++) {
        if (radio_countries[i].region == r) {
            countries[country_n++] = i;
        }
    }
    country_page = 0;
    country = country_n > 0 ? countries[0] : -1;
    station_page = 0;
}

static int pages(int n, int per) { return n <= 0 ? 1 : (n + per - 1) / per; }

static void draw_tabs(void)
{
    fill(0, 0, W, TAB_H, BG);
    const int w = W / radio_region_count;
    for (int r = 0; r < radio_region_count; r++) {
        const bool on = r == region;
        fill(r * w + 2, 2, w - 4, TAB_H - 4, on ? ACCENT : PANEL);
        const char *name = radio_region_names[r];
        small(r * w + (w - (int)strlen(name) * SMALL_W) / 2, 13, name, on ? BG : INK);
    }
}

static void pager(int x, int w, int page, int count)
{
    const int half = (w - 8) / 2;
    button(x, PAGE_Y, half, PAGE_H, "<", page > 0 ? PANEL : BG, page > 0 ? INK : DIM);
    button(x + half + 8, PAGE_Y, half, PAGE_H, ">", page + 1 < count ? PANEL : BG, page + 1 < count ? INK : DIM);
}

static void draw_countries(void)
{
    fill(C_X, LIST_Y, C_W, PAGE_Y + PAGE_H - LIST_Y, BG);
    for (int r = 0; r < C_ROWS; r++) {
        const int i = country_page * C_ROWS + r;
        if (i >= country_n) {
            break;
        }
        const int c = countries[i];
        const int y = LIST_Y + r * C_ROW;
        fill(C_X, y, C_W, C_ROW - 4, c == country ? ROW_ON : ROW);
        fit(C_X + 10, y + 7, C_W - 20, RADIO_TEXT(radio_countries[c].name), INK);
    }
    pager(C_X, C_W, country_page, pages(country_n, C_ROWS));
}

static void draw_stations(void)
{
    fill(S_X, LIST_Y, S_W, PAGE_Y + PAGE_H - LIST_Y, BG);
    if (country < 0) {
        return;
    }
    const radio_country_t *c = &radio_countries[country];
    for (int r = 0; r < S_ROWS; r++) {
        const int i = station_page * S_ROWS + r;
        if (i >= c->count) {
            break;
        }
        const int s = c->first + i;
        const int y = LIST_Y + r * S_ROW;
        const bool playing = s == stream_station();
        fill(S_X, y, S_W, S_ROW - 4, playing ? ROW_ON : ROW);
        if (playing) {
            fill(S_X, y, 6, S_ROW - 4, ACCENT);
        }
        fit(S_X + 16, y + 6, S_W - 90, RADIO_TEXT(radio_stations[s].name), INK);
        const bool https = strncmp(RADIO_TEXT(radio_stations[s].url), "https", 5) == 0;
        small(S_X + S_W - 64, y + 14, https ? "https" : "http", DIM);
    }
    pager(S_X, S_W, station_page, pages(c->count, S_ROWS));
}

static void draw_bar(void)
{
    fill(0, BAR_Y, W, H - BAR_Y, PANEL);
    const int s = stream_station();
    const st_state_t st = stream_state();
    if (s < 0 && st != ST_ERROR) {
        small(16, BAR_Y + 30, "Pick a station to listen", DIM);
    } else {
        if (s >= 0) {
            fit(16, BAR_Y + 10, 460, RADIO_TEXT(radio_stations[s].name), INK);
        }
        const char *song = stream_title();
        const char *line = st == ST_PLAYING && song[0] != '\0' ? song : stream_text();
        const uint16_t c = st == ST_PLAYING ? GREEN : st == ST_ERROR ? RED : AMBER;
        (void)kg_draw_text_small(16, BAR_Y + 48, line, (uint32_t)(strlen(line) > 56 ? 56 : strlen(line)), c);
    }
    button(490, BAR_Y + 14, 110, 54, "Stop", s >= 0 ? RED : BG, s >= 0 ? INK : DIM);
    button(616, BAR_Y + 14, 54, 54, "-", ROW, INK);
    char v[8];
    snprintf(v, sizeof v, "%d", volume);
    small(680, BAR_Y + 32, v, INK);
    button(730, BAR_Y + 14, 54, 54, "+", ROW, INK);
}

static void draw_all(void)
{
    fill(0, 0, W, H, BG);
    draw_tabs();
    draw_countries();
    draw_stations();
    draw_bar();
}

/* ---- Touches ---- */

static void tap(int x, int y)
{
    if (y < TAB_H) {
        const int r = x / (W / radio_region_count);
        if (r >= 0 && r < radio_region_count && r != region) {
            pick_region(r);
            draw_tabs();
            draw_countries();
            draw_stations();
        }
        return;
    }
    if (y >= PAGE_Y && y < PAGE_Y + PAGE_H) {
        if (x >= C_X && x < C_X + C_W) {
            const int n = pages(country_n, C_ROWS), half = (C_W - 8) / 2;
            const int to = country_page + (x < C_X + half ? -1 : 1);
            if (to >= 0 && to < n) {
                country_page = to;
                draw_countries();
            }
        } else if (x >= S_X && country >= 0) {
            const int n = pages(radio_countries[country].count, S_ROWS), half = (S_W - 8) / 2;
            const int to = station_page + (x < S_X + half ? -1 : 1);
            if (to >= 0 && to < n) {
                station_page = to;
                draw_stations();
            }
        }
        return;
    }
    if (y >= LIST_Y && y < PAGE_Y) {
        if (x >= C_X && x < C_X + C_W) {
            const int i = country_page * C_ROWS + (y - LIST_Y) / C_ROW;
            if (i < country_n && countries[i] != country) {
                country = countries[i];
                station_page = 0;
                draw_countries();
                draw_stations();
            }
        } else if (x >= S_X && country >= 0) {
            const int i = station_page * S_ROWS + (y - LIST_Y) / S_ROW;
            if (i < radio_countries[country].count) {
                stream_play(radio_countries[country].first + i);
                draw_stations();
                draw_bar();
            }
        }
        return;
    }
    if (y >= BAR_Y) {
        if (inside(x, y, 490, BAR_Y + 14, 110, 54)) {
            stream_stop();
            draw_stations();
            draw_bar();
        } else if (inside(x, y, 616, BAR_Y + 14, 54, 54) || inside(x, y, 730, BAR_Y + 14, 54, 54)) {
            volume += x < 700 ? -10 : 10;
            volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
            stream_volume(volume);
            draw_bar();
        }
    }
}

int pod_main(void)
{
    const uint32_t size = kg_screen_size();
    W = (int)(size >> 16);
    H = (int)(size & 0xFFFFU);
    uint32_t big_size = 0;
    void *memory = kg_big_memory(&big_size);
    pick_region(0);
    draw_all();
    if (!stream_init(memory, big_size)) {
        small(16, BAR_Y + 30, "Not enough memory for the player", RED);
    }
    stream_volume(volume);

    uint32_t seen = KG_TOUCH_PRESS(kg_touch()), last_check = 0;
    char shown[160] = "";
    for (;;) {
        stream_service();
        const uint32_t now = kg_time_ms();
        if (now - last_check >= 250U) { /* the bottom bar follows the player */
            last_check = now;
            char line[160];
            snprintf(line, sizeof line, "%d|%d|%s|%s", stream_station(), (int)stream_state(), stream_text(), stream_title());
            if (strcmp(line, shown) != 0) {
                strcpy(shown, line);
                draw_bar();
            }
        }
        const uint32_t t = kg_touch();
        if (KG_TOUCH_DOWN(t) && KG_TOUCH_PRESS(t) != seen) {
            seen = KG_TOUCH_PRESS(t);
            tap(KG_TOUCH_X(t), KG_TOUCH_Y(t));
        }
        kg_sleep_ms(stream_state() == ST_IDLE || stream_state() == ST_ERROR ? 15 : 2);
    }
}
