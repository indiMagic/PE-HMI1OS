/* World Radio (light): Internet radio from a built-in list of stations, by region and country. */
#ifndef RADIO_H
#define RADIO_H

#include <stdbool.h>
#include <stdint.h>

/* ---- The built-in stations (stations.c, made by tools/make-radio-stations.py) ---- */
/* Names and addresses are offsets into radio_text, so the table needs no fix-ups when loaded. */
typedef struct {
    uint32_t name;    /* offset into radio_text */
    uint8_t region;   /* index into radio_region_names */
    uint16_t first;   /* its first station in radio_stations */
    uint16_t count;
    uint8_t feature;  /* its shape on the map; 255: none (too small at this scale) */
    int16_t lon10, lat10; /* its dot, in tenths of a degree */
} radio_country_t;

typedef struct {
    uint32_t name, url; /* offsets into radio_text; the address is http:// or https:// */
    uint16_t country;
} radio_station_t;

extern const int radio_region_count;
extern const char radio_region_names[][16];
extern const int radio_country_count;
extern const int radio_station_count;
extern const radio_country_t radio_countries[];
extern const radio_station_t radio_stations[];
extern const int radio_feature_count;
/* The station text, then the map block, packed (lz.h); main.c unpacks them into big memory. */
extern const uint8_t radio_packed[];
extern const uint32_t radio_blob_size, radio_text_size, radio_packed_size;
extern const char *radio_text; /* the unpacked text */

#define RADIO_TEXT(offset) (&radio_text[(offset)])

/* ---- The world map (map.c) ---- */
#define MAP_W 800
#define MAP_H 310
#define MAP_MEMORY (MAP_W * MAP_H * 2U + 4U * 4096U)
/* Gives the map its block (the unpacked map data) and working memory (in big memory). */
bool map_init(const uint8_t *map_block, void *memory, uint32_t size);
/* Shows view 0 (the world) or 1..7 (a region); then it can be moved and zoomed. */
void map_set_view(int view);
void map_pan(int dx, int dy);   /* by pixels: the map follows a finger */
void map_zoom(float factor);    /* about the middle */
/* Draws the current view with "selected" (a country, or -1) marked. */
void map_draw(int selected);
/* Copies the drawn map to the screen at this height. */
void map_show(int y_on_screen);
/* The country at a point of the map (its shape, else the nearest dot), or -1. */
int map_pick(int x, int y);
/* Where a country's dot is on the map; false if it is outside the view. */
bool map_dot(int country, int *x, int *y);
int map_view(void);

/* ---- Playing a station (stream.c) ---- */
typedef enum { ST_IDLE, ST_CONNECTING, ST_BUFFERING, ST_PLAYING, ST_ERROR } st_state_t;

/* Gives the player its buffers (in big memory). */
bool stream_init(void *memory, uint32_t size);
#define STREAM_MEMORY (512U * 1024U)
void stream_play(int station);
void stream_stop(void);
/* Does a little of each step; call it often (every few milliseconds). */
void stream_service(void);
st_state_t stream_state(void);
int stream_station(void);
const char *stream_text(void);  /* what it is doing, or why it stopped */
const char *stream_title(void); /* the song, if the station sends it */
uint32_t stream_buffer(void);   /* percent of the receive buffer in use */
void stream_volume(int percent);

#endif
