/* World Radio (light): pick a country on the world map, or from the lists, and a station; it plays
 * over Wi-Fi. Tabs at the top: Map/List and the regions (on the map they zoom to the region). The
 * map shows a dot on each country with stations; a tap on a country lists its stations beside it.
 * At the bottom the station that plays, its song title, Stop and the volume. Drawn with the
 * kernel's fill, text and copy calls; the player runs between touches (stream.c). */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "embrin/kgate.h"
#include "lz.h"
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
#define SMALL_W 10 /* and of the small one (wide letters and digits: about 9 to 10) */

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
const char *radio_text; /* unpacked into big memory at the start */

#define TABS 8 /* Map/List, then the regions */
static bool map_mode = true;
static int view;            /* map: 0 the world, 1..7 a region */
static int picked = -1;     /* the country chosen on the map */
static int panel_x;         /* where its station list is (left or right of it) */
#define PANEL_W 330
#define PANEL_ROW 42
#define PANEL_ROWS 5
#define PANEL_PAGER_Y (TAB_H + 50 + PANEL_ROWS * PANEL_ROW + 2)
static int panel_page;
#define ZOOM_SIZE 50
static int zoom_x; /* the + and - buttons, on the side away from the panel */
#define ZOOM_IN_Y (TAB_H + MAP_H - 2 * ZOOM_SIZE - 14)
#define ZOOM_OUT_Y (TAB_H + MAP_H - ZOOM_SIZE - 6)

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
    const int w = W / TABS;
    for (int t = 0; t < TABS; t++) {
        const bool on = map_mode ? (t == 0 ? false : t == view) : t == region + 1;
        const char *name = t == 0 ? (map_mode ? "List" : "Map") : radio_region_names[t - 1];
        const uint16_t bg = t == 0 ? RGB(26, 72, 140) : on ? ACCENT : PANEL;
        fill(t * w + 2, 2, w - 4, TAB_H - 4, bg);
        small(t * w + (w - (int)strlen(name) * SMALL_W) / 2, 13, name, on ? BG : INK);
    }
}

/* ---- The map and the stations of the country picked on it ---- */

static int panel_h(void) { return picked < 0 ? 0 : PANEL_PAGER_Y + 40 - (TAB_H + 8); }

static void draw_panel(void)
{
    if (picked < 0) {
        return;
    }
    const radio_country_t *c = &radio_countries[picked];
    fill(panel_x, TAB_H + 8, PANEL_W, panel_h(), PANEL);
    char head[64];
    snprintf(head, sizeof head, "%s (%u)", RADIO_TEXT(c->name), (unsigned)c->count);
    fit(panel_x + 12, TAB_H + 16, PANEL_W - 24, head, ACCENT);
    for (int r = 0; r < PANEL_ROWS; r++) {
        const int i = panel_page * PANEL_ROWS + r;
        if (i >= c->count) {
            break;
        }
        const int s = c->first + i, y = TAB_H + 50 + r * PANEL_ROW;
        const bool playing = s == stream_station();
        fill(panel_x + 6, y, PANEL_W - 12, PANEL_ROW - 4, playing ? ROW_ON : ROW);
        fit(panel_x + 14, y + 3, PANEL_W - 84, RADIO_TEXT(radio_stations[s].name), INK);
        const bool https = strncmp(RADIO_TEXT(radio_stations[s].url), "https", 5) == 0;
        small(panel_x + PANEL_W - 60, y + 11, https ? "https" : "http", DIM);
    }
    const int n = pages(c->count, PANEL_ROWS);
    if (n > 1) {
        const int half = (PANEL_W - 18) / 2;
        button(panel_x + 6, PANEL_PAGER_Y, half, 34, "<", panel_page > 0 ? ROW : PANEL, panel_page > 0 ? INK : DIM);
        button(panel_x + 12 + half, PANEL_PAGER_Y, half, 34, ">", panel_page + 1 < n ? ROW : PANEL,
               panel_page + 1 < n ? INK : DIM);
    }
}

static void draw_map(void)
{
    map_draw(picked);
    map_show(TAB_H);
    int x = 0, y;
    if (picked >= 0 && !map_dot(picked, &x, &y)) {
        x = 0;
    }
    panel_x = x < MAP_W / 2 ? W - PANEL_W - 8 : 8; /* beside the country, not over it */
    zoom_x = panel_x > 8 ? 8 : W - ZOOM_SIZE - 8;
    if (picked >= 0) {
        draw_panel();
    } else {
        small(80, TAB_H + MAP_H - 24, "Drag to move, + and - to zoom, tap a country", DIM);
    }
    button(zoom_x, ZOOM_IN_Y, ZOOM_SIZE, ZOOM_SIZE, "+", PANEL, INK);
    button(zoom_x, ZOOM_OUT_Y, ZOOM_SIZE, ZOOM_SIZE, "-", PANEL, INK);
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
        fit(S_X + 16, y + 6, S_W - 96, RADIO_TEXT(radio_stations[s].name), INK);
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
    if (map_mode) {
        draw_map();
    } else {
        draw_countries();
        draw_stations();
    }
    draw_bar();
}

/* ---- Touches ---- */

static void tap(int x, int y)
{
    if (y < TAB_H) {
        const int t = x / (W / TABS);
        if (t == 0) { /* Map <-> List */
            map_mode = !map_mode;
            if (map_mode) {
                view = region + 1;
                map_set_view(view);
                picked = country >= 0 && radio_countries[country].region == region ? country : -1;
                panel_page = 0;
            } else {
                pick_region(view > 0 ? view - 1 : picked >= 0 ? radio_countries[picked].region : 0);
                if (picked >= 0) {
                    country = picked;
                    for (int i = 0; i < country_n; i++) {
                        if (countries[i] == picked) {
                            country_page = i / C_ROWS;
                        }
                    }
                }
            }
            draw_all();
        } else if (t > 0 && t <= radio_region_count) {
            if (map_mode) { /* the map goes to the region (again: the world) */
                view = view == t ? 0 : t;
                map_set_view(view);
                picked = picked >= 0 && radio_countries[picked].region == t - 1 ? picked : -1;
                panel_page = 0;
                draw_tabs();
                draw_map();
            } else if (t - 1 != region) {
                pick_region(t - 1);
                draw_tabs();
                draw_countries();
                draw_stations();
            }
        }
        return;
    }
    if (map_mode && y < TAB_H + MAP_H) {
        if (inside(x, y, zoom_x, ZOOM_IN_Y, ZOOM_SIZE, ZOOM_SIZE) || inside(x, y, zoom_x, ZOOM_OUT_Y, ZOOM_SIZE, ZOOM_SIZE)) {
            map_zoom(y < ZOOM_OUT_Y ? 1.6f : 1.0f / 1.6f);
            draw_map();
            return;
        }
        if (picked >= 0 && x >= panel_x && x < panel_x + PANEL_W && y < TAB_H + 8 + panel_h()) {
            const radio_country_t *c = &radio_countries[picked];
            if (y >= PANEL_PAGER_Y) { /* the panel's pages */
                const int to = panel_page + (x < panel_x + PANEL_W / 2 ? -1 : 1);
                if (to >= 0 && to < pages(c->count, PANEL_ROWS)) {
                    panel_page = to;
                    draw_panel();
                }
                return;
            }
            const int i = panel_page * PANEL_ROWS + (y - TAB_H - 50) / PANEL_ROW;
            if (y >= TAB_H + 50 && i < c->count) {
                stream_play(c->first + i);
                draw_panel();
                draw_bar();
            }
            return;
        }
        picked = map_pick(x, y - TAB_H);
        draw_map();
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
            if (map_mode) {
                draw_panel();
            } else {
                draw_stations();
            }
            draw_bar();
        } else if (inside(x, y, 616, BAR_Y + 14, 54, 54) || inside(x, y, 730, BAR_Y + 14, 54, 54)) {
            volume += x < 700 ? -10 : 10;
            volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
            stream_volume(volume);
            draw_bar();
        }
    }
}

/* True if a touch here starts moving the map (not on a button or the station panel). */
static bool on_open_map(int x, int y)
{
    if (!map_mode || y < TAB_H || y >= TAB_H + MAP_H) {
        return false;
    }
    if (inside(x, y, zoom_x, ZOOM_IN_Y, ZOOM_SIZE, 2 * ZOOM_SIZE + 8)) {
        return false;
    }
    return !(picked >= 0 && inside(x, y, panel_x, TAB_H + 8, PANEL_W, panel_h()));
}

int pod_main(void)
{
    const uint32_t size = kg_screen_size();
    W = (int)(size >> 16);
    H = (int)(size & 0xFFFFU);
    uint32_t big_size = 0;
    uint8_t *memory = kg_big_memory(&big_size);
    /* Big memory: the player's buffers, the unpacked text and map, the map's picture. */
    const uint32_t blob_room = (radio_blob_size + 3U) & ~3U;
    if (memory == NULL || big_size < STREAM_MEMORY + blob_room + MAP_MEMORY ||
        lz_decode(radio_packed, radio_packed_size, memory + STREAM_MEMORY, blob_room) != radio_blob_size) {
        fill(0, 0, W, H, BG);
        big(20, 20, "Not enough memory for the radio", RED);
        for (;;) {
            kg_sleep_ms(1000);
        }
    }
    radio_text = (const char *)(memory + STREAM_MEMORY);
    (void)stream_init(memory, STREAM_MEMORY);
    (void)map_init(memory + STREAM_MEMORY + radio_text_size, memory + STREAM_MEMORY + blob_room,
                   big_size - STREAM_MEMORY - blob_room);
    pick_region(0);
    map_set_view(0);
    draw_all();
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
        /* A touch on the open map moves it while the finger moves; a short touch picks a
         * country. Other touches act at once. */
        static bool gesture, dragged;
        static int start_x, start_y, last_x, last_y;
        static uint32_t last_move;
        const uint32_t t = kg_touch();
        const int tx = KG_TOUCH_X(t), ty = KG_TOUCH_Y(t);
        if (KG_TOUCH_DOWN(t) && KG_TOUCH_PRESS(t) != seen) {
            seen = KG_TOUCH_PRESS(t);
            if (on_open_map(tx, ty)) {
                gesture = true;
                dragged = false;
                start_x = last_x = tx;
                start_y = last_y = ty;
            } else {
                tap(tx, ty);
            }
        } else if (KG_TOUCH_DOWN(t) && gesture) {
            if (tx - start_x > 10 || start_x - tx > 10 || ty - start_y > 10 || start_y - ty > 10) {
                dragged = true;
            }
            if (dragged && (tx != last_x || ty != last_y) && now - last_move >= 50U) {
                map_pan(tx - last_x, ty - last_y);
                last_x = tx;
                last_y = ty;
                last_move = now;
                map_draw(picked);
                map_show(TAB_H);
            }
        } else if (!KG_TOUCH_DOWN(t) && gesture) {
            gesture = false;
            if (!dragged) {
                const int was = picked;
                picked = map_pick(start_x, start_y - TAB_H);
                if (picked != was) {
                    panel_page = 0;
                }
            }
            draw_map();
        }
        kg_sleep_ms(stream_state() == ST_IDLE || stream_state() == ST_ERROR ? 15 : 2);
    }
}
