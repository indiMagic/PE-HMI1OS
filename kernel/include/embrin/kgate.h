/* KGate API: the only way a Pod reaches the kernel. Versioned and append-only (GATE-05). */
#ifndef EMBRIN_KGATE_H
#define EMBRIN_KGATE_H

#include <stdint.h>

#define KG_API_MAJOR 0
#define KG_API_MINOR 12

/* Native ARM ABI: "svc #KG_SVC", call number in r12, arguments in r0-r3, result in r0. */
#define KG_SVC 0x4B

/* Call numbers. Never renumber or reuse one; add new calls at the end. */
#define KG_CALL_VERSION 0
#define KG_CALL_TIME_MS 1
#define KG_CALL_SLEEP_MS 2
#define KG_CALL_LOG 3
#define KG_CALL_EXIT 4
#define KG_CALL_SCREEN_SIZE 5 /* since 0.2 */
#define KG_CALL_FILL 6        /* since 0.2 */
#define KG_CALL_TEXT 7        /* since 0.2 */
#define KG_CALL_BLIT 8        /* since 0.3 */
#define KG_CALL_TOUCH 9       /* since 0.3 */
#define KG_CALL_SENSOR 10     /* since 0.4 */
#define KG_CALL_IO 11         /* since 0.5 */
#define KG_CALL_FILE 12       /* since 0.6 */
#define KG_CALL_BIG_MEMORY 13 /* since 0.6 */
#define KG_CALL_MEDIA 14      /* since 0.7 */
#define KG_CALL_AUDIO 15      /* since 0.7 */
#define KG_CALL_PICTURE 16    /* since 0.7 */
#define KG_CALL_SCREEN_FULL 17 /* since 0.8 */
#define KG_CALL_NET 18         /* since 0.9 */
#define KG_CALL_SOCK 19        /* since 0.10 */
#define KG_CALL_RANDOM 20      /* since 0.10 */
#define KG_CALL_CONFIG 21      /* since 0.11 */
#define KG_CALL_WIFI 22        /* since 0.12 */
#define KG_CALL_TEXT_SMALL 23  /* since 0.12 */

/* Operations of KG_CALL_MEDIA: movie files (.emv and .avi) on a memory card or USB drive, in its top
 * folder and its "movies" folder. Append only. */
#define KG_MEDIA_OPEN 0  /* index: KG_MEDIA_SD or KG_MEDIA_USB; returns the number of movies */
#define KG_MEDIA_NAME 1  /* index: which movie; buf: its name */
#define KG_MEDIA_PLAY 2  /* index: which movie; returns its size in bytes */
#define KG_MEDIA_READ 3  /* buf: the next len bytes; returns how many, 0 at the end */
#define KG_MEDIA_SEEK 4  /* index: the position the next read starts at */
#define KG_MEDIA_CLOSE 5

#define KG_MEDIA_SD 0U
#define KG_MEDIA_USB 1U
#define KG_MEDIA_NAME_MAX 63U
#define KG_MEDIA_READ_MAX 0x100000U /* most bytes of one read */

/* Errors of the kg_media_ calls. */
#define KG_ERR_MEDIA (-1)   /* nothing open, a bad argument or a read that failed */
#define KG_ERR_ABSENT (-2)  /* no card or drive */
#define KG_ERR_FORMAT (-3)  /* not FAT16 or FAT32 */
#define KG_ERR_OFF (-4)     /* switched off in embrin.cfg */

/* Argument of KG_CALL_MEDIA. */
typedef struct {
    uint32_t op, index;
    uint32_t buf, len;
} kg_media_t;

/* Operations of KG_CALL_AUDIO: sound on the headphone jack, 16-bit stereo. Append only. */
#define KG_AUDIO_START 0  /* count: samples per second, which must be KG_AUDIO_RATE */
#define KG_AUDIO_WRITE 1  /* buf: count frames (left, right); returns how many were taken */
#define KG_AUDIO_PLAYED 2 /* returns the frames played since the start */
#define KG_AUDIO_PAUSE 3  /* count: 1 to pause, 0 to go on */
#define KG_AUDIO_VOLUME 4 /* count: 0 to 100 */
#define KG_AUDIO_STOP 5

#define KG_AUDIO_RATE 48000U

/* Argument of KG_CALL_AUDIO. */
typedef struct {
    uint32_t op;
    uint32_t buf, count;
} kg_audio_t;

/* Argument of KG_CALL_PICTURE: decode a JPEG to the screen with its top left corner at (x, y).
 * Baseline colour JPEG whose width is a multiple of 16 and height of 16. */
typedef struct {
    uint32_t data, len;
    int16_t x, y;
} kg_picture_t;

/* Operations of KG_CALL_IO. Append only. Each needs its driver switched on in embrin.cfg. */
#define KG_IO_SERIAL_WRITE 0 /* tx: bytes to send */
#define KG_IO_SERIAL_READ 1  /* rx: bytes that have arrived; does not wait */
#define KG_IO_I2C 2          /* channel: 7-bit address; writes tx, then reads rx */
#define KG_IO_SPI 3          /* sends tx while receiving as many bytes into rx */
#define KG_IO_CAN_SEND 4     /* arg: 11-bit identifier; tx: up to 8 bytes */
#define KG_IO_CAN_RECEIVE 5  /* rx: identifier (4 bytes, little-endian) then up to 8 bytes */
#define KG_IO_PWM 6          /* channel; arg: frequency in Hz; rx_len: duty in thousandths */
#define KG_IO_ADC 7          /* returns millivolts */
#define KG_IO_GPIO_WRITE 8   /* channel; arg: 0 or 1 */
#define KG_IO_GPIO_READ 9    /* channel; returns 0 or 1 */

#define KG_IO_MAX 1024U /* most bytes of one operation */

/* Argument of KG_CALL_IO. */
typedef struct {
    uint32_t op, channel, arg;
    uint32_t tx, tx_len; /* address and length of what is sent */
    uint32_t rx, rx_len; /* address and room for what comes back, in the Pod's RAM */
} kg_io_t;

/* Operations of KG_CALL_FILE, on the Pod's own files. Append only. */
#define KG_FILE_READ 0   /* buf: what is read from offset */
#define KG_FILE_WRITE 1  /* buf: what is written at offset */
#define KG_FILE_SAVE 2   /* buf: the new contents of the whole file */
#define KG_FILE_SIZE 3
#define KG_FILE_REMOVE 4
#define KG_FILE_LIST 5   /* offset: which file; buf: its name */
#define KG_FILE_ROOM 6   /* free bytes of the storage */

#define KG_FILE_MAX 4096U    /* most bytes of one operation */
#define KG_FILE_NAME_MAX 31U /* letters of a file name */

/* Errors of the kg_file_ calls. */
#define KG_ERR_FILE (-1)    /* no file system, or a bad argument */
#define KG_ERR_NAME (-2)    /* a name that is not allowed */
#define KG_ERR_MISSING (-3) /* no such file */
#define KG_ERR_FULL (-4)    /* no room left in the storage */

/* Argument of KG_CALL_FILE. */
typedef struct {
    uint32_t op;
    uint32_t name, name_len; /* address and length of the file's name */
    uint32_t offset;
    uint32_t buf, len;       /* address and length of the data, or room for it */
} kg_file_t;

/* Sensors for KG_CALL_SENSOR, each with the structure it fills. Append only. */
#define KG_SENSOR_SOUND 0    /* kg_sound_t */
#define KG_SENSOR_CHIP 1     /* kg_chip_t */
#define KG_SENSOR_CONTROLS 2 /* kg_controls_t */

#define KG_SOUND_SAMPLES 512

typedef struct {
    uint32_t rate;                     /* samples per second */
    int16_t samples[KG_SOUND_SAMPLES]; /* the most recent microphone samples */
} kg_sound_t;

typedef struct {
    int32_t temperature_mc; /* processor temperature in thousandths of a degree C */
    uint32_t supply_mv;     /* analog supply in millivolts */
    uint32_t battery_mv;    /* backup battery in millivolts */
} kg_chip_t;

#define KG_CONTROL_UP 0x01U
#define KG_CONTROL_DOWN 0x02U
#define KG_CONTROL_LEFT 0x04U
#define KG_CONTROL_RIGHT 0x08U
#define KG_CONTROL_SELECT 0x10U
#define KG_CONTROL_BUTTON 0x20U

typedef struct {
    uint32_t pressed; /* KG_CONTROL_ bits */
} kg_controls_t;

/* Argument of KG_CALL_BLIT: copy a w by h RGB565 rectangle to (x, y). */
typedef struct {
    int16_t x, y, w, h;
    uint16_t stride;   /* pixels from one source row to the next */
    uint16_t reserved; /* 0 */
    uint32_t pixels;   /* address of the first pixel, in the Pod's RAM or code */
} kg_blit_t;

/* Fields of the kg_touch() result. The press counter changes with every new touch. */
#define KG_TOUCH_DOWN(t) ((t) >> 31)
#define KG_TOUCH_PRESS(t) (((t) >> 24) & 0x7FU)
#define KG_TOUCH_X(t) ((int)(((t) >> 12) & 0xFFFU))
#define KG_TOUCH_Y(t) ((int)((t) & 0xFFFU))

/* Argument of the drawing calls. Coordinates are relative to the Pod's part of the screen. */
typedef struct {
    int16_t x, y, w, h;
    uint16_t color;    /* RGB565 */
    uint16_t text_len; /* KG_CALL_TEXT only */
    uint32_t text;     /* KG_CALL_TEXT only: address of the characters */
} kg_draw_t;

/* Returns the kernel's KGate version as (major << 16) | minor. */
uint32_t kg_version(void);
/* Returns milliseconds since boot. */
uint32_t kg_time_ms(void);
/* Suspends the Pod for at least ms milliseconds. */
void kg_sleep_ms(uint32_t ms);
/* Writes len bytes of text to the system log; returns 0, or a negative error. */
int32_t kg_log(const char *text, uint32_t len);
/* Ends the Pod and returns to Home. */
_Noreturn void kg_exit(int32_t code);
/* Returns the size of the Pod's drawing area as (width << 16) | height. */
uint32_t kg_screen_size(void);
/* Fills a rectangle with an RGB565 color; returns 0, or a negative error. */
int32_t kg_fill_rect(int x, int y, int w, int h, uint16_t color);
/* Draws len characters in an RGB565 color; returns 0, or a negative error. */
int32_t kg_draw_text(int x, int y, const char *text, uint32_t len, uint16_t color);
/* Since 0.12: like kg_draw_text in the smaller font (about two thirds of its size). */
int32_t kg_draw_text_small(int x, int y, const char *text, uint32_t len, uint16_t color);
/* Copies a rectangle of pixels to the screen; returns 0, or a negative error. */
int32_t kg_blit(int x, int y, int w, int h, const uint16_t *pixels, int stride);
/* Returns the touch state in the Pod's area; see the KG_TOUCH_ macros. */
uint32_t kg_touch(void);
/* Reads a KG_SENSOR_ into its structure; returns 0, or a negative error. */
int32_t kg_sensor(uint32_t id, void *out);

/* The calls below return a negative number if the driver is off or the operation fails. */
/* Sends bytes on the serial port; returns how many were sent. */
int32_t kg_serial_write(const void *data, uint32_t len);
/* Takes bytes that have arrived on the serial port; returns how many, possibly 0. */
int32_t kg_serial_read(void *data, uint32_t room);
/* Writes tx_len bytes to an I2C device, then reads rx_len; returns 0. */
int32_t kg_i2c(uint32_t address, const void *tx, uint32_t tx_len, void *rx, uint32_t rx_len);
/* Exchanges len bytes on SPI with chip select low; returns 0. */
int32_t kg_spi(const void *tx, void *rx, uint32_t len);
/* Sends a CAN frame of up to 8 bytes; returns 0. */
int32_t kg_can_send(uint32_t id, const void *data, uint32_t len);
/* Takes a received CAN frame; returns its length, or -1 if there is none. */
int32_t kg_can_receive(uint32_t *id, uint8_t data[8]);
/* Sets a PWM output; 0 Hz switches it off; returns 0. */
int32_t kg_pwm(uint32_t channel, uint32_t hz, uint32_t permille);
/* Returns the voltage on an analog input in millivolts. */
int32_t kg_adc_mv(uint32_t channel);
/* Makes a pin an output at the given level; returns 0. */
int32_t kg_gpio_write(uint32_t channel, int level);
/* Makes a pin an input and returns its level. */
int32_t kg_gpio_read(uint32_t channel);

/* Gives the Pod a large block of external RAM, zeroed, and its size; NULL and 0 if there is
 * none. It is slower than the Pod's own RAM and is wiped when the Pod ends. */
void *kg_big_memory(uint32_t *size);

/* The Pod's own files, kept after it ends. Each change happens completely or not at all. */
/* Reads up to len bytes from offset; returns how many, 0 at the end. */
int32_t kg_file_read(const char *name, uint32_t offset, void *buffer, uint32_t len);
/* Writes len bytes at offset, making or lengthening the file; returns len. */
int32_t kg_file_write(const char *name, uint32_t offset, const void *data, uint32_t len);
/* Replaces the whole file; returns len. */
int32_t kg_file_save(const char *name, const void *data, uint32_t len);
/* Returns a file's size. */
int32_t kg_file_size(const char *name);
/* Removes a file; returns 0. */
int32_t kg_file_remove(const char *name);
/* Copies the name of file number index, with its ending 0; returns its length. */
int32_t kg_file_list(uint32_t index, char name[KG_FILE_NAME_MAX + 1U]);
/* Returns the free bytes of the storage, which all Pods share. */
int32_t kg_file_room(void);

/* Opens the card or drive; returns how many movies it holds. */
int32_t kg_media_open(uint32_t source);
/* Copies the name of movie number index, with its ending 0; returns its length. */
int32_t kg_media_name(uint32_t index, char name[KG_MEDIA_NAME_MAX + 1U]);
/* Starts reading movie number index; returns its size. */
int32_t kg_media_play(uint32_t index);
/* Reads the next bytes of the movie; returns how many, 0 at the end. */
int32_t kg_media_read(void *buffer, uint32_t len);
/* Moves to a position in the movie; returns 0. */
int32_t kg_media_seek(uint32_t position);
/* Lets go of the card or drive. */
int32_t kg_media_close(void);

/* Starts sound output at KG_AUDIO_RATE; returns 0. */
int32_t kg_audio_start(uint32_t rate);
/* Queues frames of left and right samples; returns how many fitted, possibly 0. */
int32_t kg_audio_write(const int16_t *samples, uint32_t frames);
/* Returns how many frames have been played since kg_audio_start. */
int32_t kg_audio_played(void);
int32_t kg_audio_pause(int paused);
int32_t kg_audio_volume(uint32_t percent);
int32_t kg_audio_stop(void);

/* Decodes a JPEG to the screen; returns (width << 16) | height, or a negative error. */
int32_t kg_picture(const void *jpeg, uint32_t len, int x, int y);
/* Since 0.8: a non-zero "on" gives the Pod the whole screen, without the bar at the top; drawing
 * and touches then count from the screen's corner. The screen is cleared either way. While on,
 * holding the top right corner for two seconds closes the Pod. */
int32_t kg_screen_full(int on);

/* Since 0.9: Ethernet. Needs "ethernet = on" in embrin.cfg. The driver starts at the first call,
 * gets an address by DHCP, and stops when the Pod ends. */
#define KG_NET_NO_LINK 0U /* no cable */
#define KG_NET_LINK 1U    /* cable in, no address yet */
#define KG_NET_READY 2U   /* address received */
typedef struct {
    uint32_t state;      /* KG_NET_ */
    uint32_t speed_mbit; /* 10 or 100; 0 without a link */
    uint32_t full;       /* 1: full duplex */
    uint8_t mac[6];
    uint16_t flags;      /* KG_NET_UNMANAGED */
    uint32_t ip, mask, gateway; /* IPv4: the first number is the lowest byte; 0 until ready */
} kg_net_t;
#define KG_NET_UNMANAGED 1U /* the PHY could not be read: link and speed are assumed (100 Mbit/s full) */
/* Fills "out"; returns 0, KG_ERR_OFF if embrin.cfg switches it off, or -1 if it cannot start. */
int32_t kg_net_status(kg_net_t *out);

/* Since 0.10: TCP sockets, name lookup and the clock. The network must have an address (see
 * kg_net_status). Every call returns at once, so a Pod waits and tries again. At most 3 sockets are
 * open at once. TLS is not in the kernel: a Pod brings its own. */
#define KG_SOCK_OPEN 0 /* "buf": host name or dotted address, "len" its length, "arg" the port; returns a handle */
#define KG_SOCK_STATE 1
#define KG_SOCK_SEND 2
#define KG_SOCK_RECV 3
#define KG_SOCK_CLOSE 4
#define KG_SOCK_TIME 5 /* seconds since 1970, or 0 while the clock is not set */
#define KG_SOCK_OPEN_TLS 6 /* since 0.12: like KG_SOCK_OPEN, encrypted with TLS (https); -1 without TLS */
#define KG_SOCK_CONNECTING 0
#define KG_SOCK_CONNECTED 1
#define KG_SOCK_CLOSED 2 /* the other side closed; read what is left */
#define KG_SOCK_FAILED 3
typedef struct {
    uint32_t op;     /* KG_SOCK_ */
    int32_t handle;
    uint32_t buf;    /* address in the Pod's RAM or big memory */
    uint32_t len;
    uint32_t arg;
} kg_sock_t;
/* Returns the result of the operation (see the list above), or -1 on an error. */
int32_t kg_sock(uint32_t op, int32_t handle, void *buf, uint32_t len, uint32_t arg);
/* Since 0.10: fills "buf" (up to 256 bytes) with random bytes from the hardware generator, which
 * is good enough for keys; returns 0, or -1 on an error. */
int32_t kg_random(void *buf, uint32_t len);

/* Since 0.11: embrin.cfg. Only the Settings Pod may write it or restart the board (rule: only Settings
 * writes embrin.cfg). Every Pod may read it. */
#define KG_CFG_READ 0    /* copies the text to "buf"; returns its length */
#define KG_CFG_WRITE 1   /* saves "buf" ("len" bytes) as the new embrin.cfg; 0, or negative if refused or failed */
#define KG_CFG_RESTART 2 /* restarts the board so the new file takes effect */
#define KG_CFG_DRIVER 3  /* "arg": driver number; copies its name to "buf"; returns 1 if on by default, 0 if not, -1 past the last */
typedef struct {
    uint32_t op;  /* KG_CFG_ */
    uint32_t buf; /* address in the Pod's RAM */
    uint32_t len;
    uint32_t arg;
} kg_config_t;
/* Returns the result of the operation, or a negative number. */
int32_t kg_config(uint32_t op, void *buf, uint32_t len, uint32_t arg);

/* Since 0.12: Wi-Fi. Every Pod may scan and read the state; only the Settings Pod may join or forget
 * (it also saves the choice in embrin.cfg with kg_config). Append only. */
#define KG_WIFI_SCAN 0    /* starts looking for networks; 0, or negative without Wi-Fi */
#define KG_WIFI_RESULTS 1 /* "buf": room for "len" kg_wifi_network_t; returns how many, or KG_WIFI_BUSY */
#define KG_WIFI_STATE 2   /* "buf": a kg_wifi_state_t; returns its state */
#define KG_WIFI_JOIN 3    /* "buf": a kg_wifi_join_t; joins now (Settings only) */
#define KG_WIFI_FORGET 4  /* leaves the network and joins none (Settings only) */
#define KG_WIFI_BUSY (-2) /* the scan is still running */
#define KG_WIFI_OFF 0        /* no network chosen */
#define KG_WIFI_NO_MODULE 1  /* no Wi-Fi on this board, or it does not answer */
#define KG_WIFI_SEARCHING 2  /* the chosen network is not in range (yet) */
#define KG_WIFI_CONNECTING 3 /* joining: checking the password */
#define KG_WIFI_ADDRESS 4    /* joined, asking the router for an address */
#define KG_WIFI_CONNECTED 5
#define KG_WIFI_FAILED 6     /* the last try failed (wrong password?); it tries again */
typedef struct {
    char ssid[33];
    uint8_t signal; /* 0-100 */
    uint8_t channel;
    uint8_t secure; /* 1: needs a password */
} kg_wifi_network_t;
typedef struct {
    uint32_t state;  /* KG_WIFI_OFF .. KG_WIFI_FAILED */
    uint32_t signal; /* 0-100 while connected */
    char ssid[36];   /* the chosen network */
} kg_wifi_state_t;
typedef struct {
    char ssid[36];
    char password[68]; /* empty for an open network */
} kg_wifi_join_t;
typedef struct {
    uint32_t op;  /* KG_WIFI_ */
    uint32_t buf; /* address in the Pod's RAM */
    uint32_t len;
    uint32_t arg;
} kg_wifi_t;
/* Returns the result of the operation, or a negative number. */
int32_t kg_wifi(uint32_t op, void *buf, uint32_t len);

#endif
