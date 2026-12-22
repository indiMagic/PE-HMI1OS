/* World Radio (light): Internet radio from a built-in list of stations, by region and country. */
#ifndef RADIO_H
#define RADIO_H

#include <stdbool.h>
#include <stdint.h>

/* ---- The built-in stations (stations.c, made by tools/make-radio-stations.py) ---- */
/* Names and addresses are offsets into radio_text, so the table needs no fix-ups when loaded. */
typedef struct {
    uint32_t name;  /* offset into radio_text */
    uint8_t region; /* index into radio_region_names */
    uint16_t first; /* its first station in radio_stations */
    uint16_t count;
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
extern const char radio_text[];

#define RADIO_TEXT(offset) (&radio_text[(offset)])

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
