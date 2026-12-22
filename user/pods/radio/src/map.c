/* The world map of the Radio Pod: country shapes (Natural Earth 110m, unpacked into big memory by
 * main.c) drawn into a picture in big memory, then copied to the screen in one call. A view is the
 * whole world or one region; each country with stations has a dot, and a tap picks the nearest. */
#include <math.h>
#include <string.h>

#include "embrin/kgate.h"
#include "radio.h"

#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define OCEAN RGB(12, 22, 40)
#define LAND RGB(44, 58, 82)
#define LAND_ON RGB(150, 84, 20)
#define BORDER RGB(84, 102, 134)
#define DOT RGB(255, 138, 0)
#define DOT_ON RGB(255, 255, 255)
#define MAX_RING 4096

typedef struct {
    float lon0, lat0, lon1, lat1;
} box_t;

/* 0: the world (without Antarctica); 1..7: the regions, in the order of radio_region_names. */
static const box_t boxes[8] = {
    {-170.0f, -57.0f, 180.0f, 80.0f}, /* world */
    {-25.0f, 34.0f, 45.0f, 71.0f},     /* Europe */
    {-170.0f, 7.0f, -50.0f, 75.0f},    /* North America */
    {-92.0f, -56.0f, -32.0f, 14.0f},   /* South America */
    {60.0f, -11.0f, 150.0f, 55.0f},    /* Asia */
    {24.0f, 12.0f, 64.0f, 43.0f},      /* Middle East */
    {-20.0f, -36.0f, 55.0f, 38.0f},    /* Africa */
    {110.0f, -48.0f, 180.0f, 0.0f},    /* Oceania */
};

static const uint8_t *shapes; /* the map block (see tools/make-radio-stations.py) */
static uint16_t *frame;       /* MAP_W x MAP_H */
static int16_t *xs, *ys;      /* one ring on the screen */
static int view;
static float centre_lon, centre_lat, scale_x, scale_y; /* pixels per degree */
static float base_scale; /* the whole world's scale, the smallest */

bool map_init(const uint8_t *map_block, void *memory, uint32_t size)
{
    if (size < MAP_MEMORY) {
        return false;
    }
    shapes = map_block;
    frame = memory;
    xs = (int16_t *)(void *)((uint8_t *)memory + MAP_W * MAP_H * 2U);
    ys = xs + MAX_RING;
    return true;
}

/* The scale follows the latitude in the middle (east-west distances shrink towards the poles). */
static void set_scale(float k)
{
    const float max = base_scale * 14.0f;
    k = k < base_scale ? base_scale : k > max ? max : k;
    scale_y = k;
    scale_x = k * cosf(centre_lat * 3.14159265f / 180.0f);
}

/* Keeps the view over the map (latitudes -58 .. 82). */
static void clamp(void)
{
    const float half = (float)MAP_H * 0.5f / scale_y;
    const float top = 82.0f - half, bottom = -58.0f + half;
    centre_lat = top < bottom ? 12.0f : centre_lat > top ? top : centre_lat < bottom ? bottom : centre_lat;
    centre_lon = centre_lon < -180.0f ? -180.0f : centre_lon > 190.0f ? 190.0f : centre_lon;
}

void map_set_view(int v)
{
    view = v;
    const box_t *b = &boxes[v];
    const box_t *w = &boxes[0];
    base_scale = (float)MAP_W / ((w->lon1 - w->lon0) * cosf(11.0f * 3.14159265f / 180.0f));
    centre_lon = (b->lon0 + b->lon1) * 0.5f;
    centre_lat = (b->lat0 + b->lat1) * 0.5f;
    const float shrink = cosf(centre_lat * 3.14159265f / 180.0f);
    const float kx = (float)MAP_W / ((b->lon1 - b->lon0) * shrink), ky = (float)MAP_H / (b->lat1 - b->lat0);
    set_scale(kx < ky ? kx : ky);
    clamp();
    set_scale(scale_y);
}

void map_pan(int dx, int dy)
{
    centre_lon -= (float)dx / scale_x;
    centre_lat += (float)dy / scale_y;
    clamp();
    set_scale(scale_y);
}

void map_zoom(float factor)
{
    set_scale(scale_y * factor);
    clamp();
    set_scale(scale_y);
}

static int to_x(float lon) { return (int)lroundf((float)MAP_W * 0.5f + (lon - centre_lon) * scale_x); }
static int to_y(float lat) { return (int)lroundf((float)MAP_H * 0.5f - (lat - centre_lat) * scale_y); }

static int16_t s16(const uint8_t *p) { return (int16_t)(uint16_t)(p[0] | p[1] << 8); }

static void plot(int x, int y, uint16_t c)
{
    if ((unsigned)x < MAP_W && (unsigned)y < MAP_H) {
        frame[y * MAP_W + x] = c;
    }
}

static void line(int x0, int y0, int x1, int y1, uint16_t c)
{
    const int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
    const int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (int guard = 0; guard < 4000; guard++) {
        plot(x0, y0, c);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

/* Fills the ring xs/ys (n points) with even-odd scan lines. */
static void fill_ring(int n, uint16_t c)
{
    int top = MAP_H, bottom = -1;
    for (int i = 0; i < n; i++) {
        top = ys[i] < top ? ys[i] : top;
        bottom = ys[i] > bottom ? ys[i] : bottom;
    }
    top = top < 0 ? 0 : top;
    bottom = bottom >= MAP_H ? MAP_H - 1 : bottom;
    int cross[64];
    for (int y = top; y <= bottom; y++) {
        const float fy = (float)y + 0.5f;
        int count = 0;
        for (int i = 0, j = n - 1; i < n; j = i++) {
            const float yi = ys[i], yj = ys[j];
            if ((yi > fy) != (yj > fy) && count < 64) {
                cross[count++] = (int)((float)xs[j] + (fy - yj) * (float)(xs[i] - xs[j]) / (yi - yj));
            }
        }
        for (int a = 1; a < count; a++) { /* sort the crossings */
            const int v = cross[a];
            int b = a - 1;
            while (b >= 0 && cross[b] > v) {
                cross[b + 1] = cross[b];
                b--;
            }
            cross[b + 1] = v;
        }
        for (int k = 0; k + 1 < count; k += 2) {
            int x0 = cross[k] < 0 ? 0 : cross[k], x1 = cross[k + 1] >= MAP_W ? MAP_W - 1 : cross[k + 1];
            for (int x = x0; x <= x1; x++) {
                frame[y * MAP_W + x] = c;
            }
        }
    }
}

static void dot(int cx, int cy, int r, uint16_t c)
{
    for (int y = -r; y <= r; y++) {
        for (int x = -r; x <= r; x++) {
            if (x * x + y * y <= r * r) {
                plot(cx + x, cy + y, c);
            }
        }
    }
}

bool map_dot(int country, int *x, int *y)
{
    const radio_country_t *c = &radio_countries[country];
    *x = to_x((float)c->lon10 / 10.0f);
    *y = to_y((float)c->lat10 / 10.0f);
    return *x >= 0 && *x < MAP_W && *y >= 0 && *y < MAP_H;
}

void map_draw(int selected)
{
    for (uint32_t i = 0; i < MAP_W * MAP_H; i++) {
        frame[i] = OCEAN;
    }
    const int chosen = selected >= 0 ? radio_countries[selected].feature : -1;
    for (int pass = 0; pass < 2; pass++) { /* 0: shapes, 1: borders on top */
        const uint8_t *p = shapes;
        const int rings = s16(p);
        p += 2;
        for (int r = 0; r < rings; r++) {
            const int feature = p[0];
            const int n = (uint16_t)s16(p + 1);
            int lon = s16(p + 3), lat = s16(p + 5);
            p += 7;
            int count = 0;
            for (int i = 0; i < n; i++) {
                if (i > 0) {
                    if ((int8_t)p[0] == -128) {
                        lon += s16(p + 1);
                        lat += s16(p + 3);
                        p += 5;
                    } else {
                        lon += (int8_t)p[0];
                        lat += (int8_t)p[1];
                        p += 2;
                    }
                }
                if (count < MAX_RING) {
                    xs[count] = (int16_t)to_x((float)lon / 10.0f);
                    ys[count] = (int16_t)to_y((float)lat / 10.0f);
                    count++;
                }
            }
            if (pass == 0) {
                fill_ring(count, feature == chosen ? LAND_ON : LAND);
            } else {
                for (int i = 0; i < count; i++) {
                    const int j = i + 1 < count ? i + 1 : 0;
                    line(xs[i], ys[i], xs[j], ys[j], BORDER);
                }
            }
        }
    }
    for (int c = 0; c < radio_country_count; c++) {
        int x, y;
        if (map_dot(c, &x, &y)) {
            dot(x, y, c == selected ? 6 : 3, c == selected ? DOT_ON : DOT);
            if (c == selected) {
                dot(x, y, 3, DOT);
            }
        }
    }
}

void map_show(int y_on_screen)
{
    (void)kg_blit(0, y_on_screen, MAP_W, MAP_H, frame, MAP_W);
}

/* The feature whose shape holds the point, or -1. */
static int feature_at(int x, int y)
{
    const uint8_t *p = shapes;
    const int rings = s16(p);
    p += 2;
    for (int r = 0; r < rings; r++) {
        const int feature = p[0];
        const int n = (uint16_t)s16(p + 1);
        int lon = s16(p + 3), lat = s16(p + 5);
        p += 7;
        int count = 0;
        for (int i = 0; i < n; i++) {
            if (i > 0) {
                if ((int8_t)p[0] == -128) {
                    lon += s16(p + 1);
                    lat += s16(p + 3);
                    p += 5;
                } else {
                    lon += (int8_t)p[0];
                    lat += (int8_t)p[1];
                    p += 2;
                }
            }
            if (count < MAX_RING) {
                xs[count] = (int16_t)to_x((float)lon / 10.0f);
                ys[count] = (int16_t)to_y((float)lat / 10.0f);
                count++;
            }
        }
        bool in = false;
        for (int i = 0, j = count - 1; i < count; j = i++) {
            if ((ys[i] > y) != (ys[j] > y) &&
                x < xs[j] + (y - ys[j]) * (xs[i] - xs[j]) / (float)(ys[i] - ys[j])) {
                in = !in;
            }
        }
        if (in) {
            return feature;
        }
    }
    return -1;
}

int map_pick(int x, int y)
{
    const int feature = feature_at(x, y); /* a tap inside a country with stations picks it */
    if (feature >= 0) {
        for (int c = 0; c < radio_country_count; c++) {
            if (radio_countries[c].feature == feature) {
                return c;
            }
        }
    }
    int best = -1, best_d = 30 * 30; /* else the nearest dot (small countries have no shape) */
    for (int c = 0; c < radio_country_count; c++) {
        int cx, cy;
        if (map_dot(c, &cx, &cy)) {
            const int d = (cx - x) * (cx - x) + (cy - y) * (cy - y);
            if (d < best_d) {
                best_d = d;
                best = c;
            }
        }
    }
    return best;
}

int map_view(void) { return view; }
