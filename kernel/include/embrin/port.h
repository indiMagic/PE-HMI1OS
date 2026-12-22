/* Driver interface: what every port provides to the kernel. Versioned and append-only. */
#ifndef EMBRIN_PORT_H
#define EMBRIN_PORT_H

#include <stdbool.h>
#include <stdint.h>

/* Writes one line to the system log. */
void port_log(const char *line);
/* Toggles the "system alive" indicator. */
void port_heartbeat(void);
/* Returns the RAM area a running Pod gets for its stack, variables and heap. */
void port_pod_memory(uint8_t **base, uint32_t *size);
/* Returns the KPOD_ARCH_* value this CPU runs. */
uint16_t port_pod_arch(void);
/* Tells the port which OS task must run sandboxed; NULL for none. */
void port_pod_task(const void *task);

/* Returns the RGB565 frame being drawn (stride = width); it is not yet visible. */
uint16_t *port_display_buffer(uint16_t *width, uint16_t *height);
/* Shows the drawn frame; the next buffer starts with the same contents. */
void port_display_present(void);
/* True once for each new touch, with its screen position. */
bool port_touch(uint16_t *x, uint16_t *y);
/* Returns the next developer console character, or -1 if there is none. */
int port_console_getc(void);
/* Number of places a Pod image can be stored. */
uint32_t port_pod_store_count(void);
/* Returns Pod flash place number index, readable and executable there, and its size. */
uint8_t *port_pod_store(uint32_t index, uint32_t *size);
/* Lets the Pod task run code (read only) from one flash place and use at least ram_size bytes
 * of the Pod RAM; returns how many bytes it can use. code NULL removes all Pod access. */
uint32_t port_pod_protect(const void *code, uint32_t code_size, uint32_t ram_size);
/* True while the screen is touched, with the position. */
bool port_touch_state(uint16_t *x, uint16_t *y);
/* Fills the structure of a KG_SENSOR_, starting its driver if needed; false if not available. */
bool port_sensor_read(uint32_t id, void *out);
/* Shuts down every sensor that was started. */
void port_sensors_stop(void);
/* Like port_display_present, when only these rows were drawn since the last one.
 * rows 0 only swaps: the caller must repaint everything it drew before it next draws elsewhere. */
void port_display_present_rows(uint16_t y, uint16_t rows);
/* Returns the area a running Pod gets, besides its RAM, to draw its frame in. */
void port_pod_frame(uint8_t **base, uint32_t *size);
/* Erases one Pod place. Refuses a place that holds anything but a Pod. No Pod may be running. */
bool port_pod_store_erase(uint32_t index);
/* Erases a place, writes a Pod image there and reads it back. Same rule as above. */
bool port_pod_store_write(uint32_t index, const uint8_t *image, uint32_t size);
/* For an image too large to hold: erases a place for size bytes (the older Pod there goes too).
 * Same rule as above; follow with port_pod_store_append calls, then port_pod_store_abort if one failed. */
bool port_pod_store_begin(uint32_t index, uint32_t size);
/* Writes size bytes at byte offset of the place made ready by port_pod_store_begin and reads them back. */
bool port_pod_store_append(uint32_t index, uint32_t offset, const uint8_t *data, uint32_t size);
/* Leaves the blocks for size bytes blank, not half a Pod. */
void port_pod_store_abort(uint32_t index, uint32_t size);
/* Number of places Pods can be installed from, such as a memory card. */
uint32_t port_media_count(void);
/* The name of a source, for the screen. */
const char *port_media_name(uint32_t media);
/* Makes a source ready; returns NULL, or why it cannot be used. */
const char *port_media_open(uint32_t media);
/* Reads one 512-byte sector of an opened source. */
bool port_media_read(uint32_t media, uint32_t sector, uint8_t *buffer);
/* Stops a source that was opened, when nothing more will be read from it. */
void port_media_close(uint32_t media);
/* Returns a large RAM area for loading a .kpod file before it is written. A Pod place is one
 * erase block; an image may fill several, and port_pod_store gives the room to the end. */
void port_staging(uint8_t **base, uint32_t *size);

/* A driver the port offers; embrin.cfg switches it by name. */
typedef struct {
    const char *name;
    const char *pins; /* the pins only it uses, separated by spaces; "" for none */
    bool default_on;  /* used when embrin.cfg does not say */
} port_driver_t;

/* Driver number index, or NULL past the last one. */
const port_driver_t *port_driver(uint32_t index);
/* Enables a driver (speed 0: its default). It takes no RAM or pins until a Pod uses it. */
bool port_driver_start(uint32_t index, uint32_t speed, bool loopback);
/* Copy 0 or 1 of embrin.cfg in flash and the room it has, or NULL. */
const uint8_t *port_config(uint32_t copy, uint32_t *size);
/* One KG_IO_ operation. The kernel has checked the buffers. Negative if it cannot be done. */
int32_t port_io(uint32_t op, uint32_t channel, uint32_t arg, const uint8_t *tx, uint32_t tx_len,
                uint8_t *rx, uint32_t rx_len);
/* Stops whatever port_io started. */
void port_io_stop(void);

/* The file area: returns how many blocks of *block_size bytes it has, 0 if none. */
uint32_t port_fs_blocks(uint32_t *block_size);
/* Reads from a block of the file area. */
bool port_fs_read(uint32_t block, uint32_t offset, void *buffer, uint32_t size);
/* Programs erased bytes of a block (even offset and size); data must be in RAM. */
bool port_fs_program(uint32_t block, uint32_t offset, const void *data, uint32_t size);
/* Erases one block of the file area. */
bool port_fs_erase(uint32_t block);
/* The large memory a Pod may ask for: where it is and how big; size 0 if there is none. */
void port_pod_big(uint8_t **base, uint32_t *size);
/* Lets the Pod task read and write it; port_pod_protect(NULL, ...) takes it away again. */
void port_pod_big_open(void);
/* Number of erase blocks of the whole external flash, for erasing all of it. */
uint32_t port_flash_blocks(void);
/* Erases block number index, whatever it holds, unless it is blank already. No Pod may be
 * running. Only for the user's own "erase all" in the Menu. */
bool port_flash_erase_block(uint32_t index);

/* With watch true: keeps the USB port powered and returns true while something is plugged in; call
 * it often from Home. With watch false: stops watching (before the Menu or a Pod uses the port). */
bool port_usb_attached(bool watch);
/* Reads count 512-byte sectors of an opened source in one go. */
bool port_media_read_many(uint32_t media, uint32_t sector, uint8_t *buffer, uint32_t count);
/* Starts 48 kHz 16-bit stereo output; false if there is no sound or it is switched off. */
bool port_audio_start(void);
/* Queues up to frames stereo frames; returns how many were taken. */
uint32_t port_audio_write(const int16_t *samples, uint32_t frames);
/* Frames of queued sound played since port_audio_start. */
uint32_t port_audio_played(void);
void port_audio_pause(bool paused);
/* 0 to 100. */
void port_audio_volume(uint32_t percent);
void port_audio_stop(void);

/* Ethernet (since interface 0.9). The driver starts on the first port_net_status. */
#define PORT_NET_NO_LINK 0U /* no cable */
#define PORT_NET_LINK 1U    /* cable in, no address yet */
#define PORT_NET_READY 2U   /* an address was given by DHCP */
typedef struct {
    uint32_t state;      /* PORT_NET_ */
    uint32_t speed_mbit; /* 10 or 100; 0 without a link */
    bool full;           /* full duplex */
    bool unmanaged;      /* no answer from the PHY: speed assumed, link not known */
    uint8_t mac[6];
    uint32_t ip, mask, gateway; /* IPv4, first byte in the lowest byte; 0 until ready */
} port_net_t;
/* Whether embrin.cfg switches the driver on. */
bool port_net_enabled(void);
/* Starts the driver if needed and fills "out"; false if it is off or cannot start. */
bool port_net_status(port_net_t *out);
/* Takes the driver down and frees its pins and memory. */
void port_net_stop(void);

/* TCP sockets, name lookup and the clock (since interface 0.10). Every call returns at once; the
 * caller waits. Needs the driver to be running and to have an address. */
#define PORT_SOCK_OPEN 0  /* buf, len: host name or dotted address; arg: port. Returns a handle */
#define PORT_SOCK_STATE 1 /* returns PORT_SOCK_CONNECTING .. PORT_SOCK_FAILED */
#define PORT_SOCK_SEND 2  /* buf, len. Returns the bytes taken (0: full, try again) */
#define PORT_SOCK_RECV 3  /* buf, len = room. Returns the bytes read (0: none yet) */
#define PORT_SOCK_CLOSE 4
#define PORT_SOCK_CONNECTING 0
#define PORT_SOCK_CONNECTED 1
#define PORT_SOCK_CLOSED 2 /* the other side closed; read what is left */
#define PORT_SOCK_FAILED 3
#define PORT_SOCK_ERR (-1)
int32_t port_sock(uint32_t op, int32_t handle, void *buf, uint32_t len, uint32_t arg);
/* Seconds since 1970 from the network clock; 0 until it has been set. */
uint32_t port_net_time(void);
/* Fills "out" with random bytes from the hardware generator (since interface 0.10). */
bool port_random(void *out, uint32_t length);
/* Decodes a JPEG into the drawing canvas at (x, y), no larger than max_w by max_h; returns
 * (width << 16) | height, or -1. */
int32_t port_picture_decode(const uint8_t *jpeg, uint32_t len, uint32_t x, uint32_t y,
                            uint32_t max_w, uint32_t max_h);

/* Since 0.11: writes "size" bytes (header and text) as copy 0 or 1 of embrin.cfg: erases that block first. */
bool port_config_write(uint32_t copy, const void *data, uint32_t size);
/* Restarts the board. */
void port_restart(void);
/* The network address settings from embrin.cfg; call before the first port_net_status. With "dhcp" true
 * the other numbers are ignored. Addresses have the first number in the lowest byte. */
void port_net_configure(bool dhcp, uint32_t ip, uint32_t mask, uint32_t gateway, uint32_t dns);

/* Boards whose Pod store cannot be executed from (Pods on an eMMC card), since interface 0.12.
 * port_pod_link: the address a Pod image kept at "image" (a pointer from port_pod_store) is linked to
 * run at. The weak default is "image" itself: the Pod runs where it is stored.
 * port_pod_exec: makes the checked image ready to run and returns where it runs; NULL if that fails.
 * The weak default returns "image". A board that copies the Pod somewhere (to RAM) does it here. */
uint32_t port_pod_link(const uint8_t *image);
const uint8_t *port_pod_exec(const uint8_t *image, uint32_t size);
/* A faster place to run a small Pod from, such as internal RAM on a board whose Pods otherwise run
 * from external memory (since interface 0.12). Returns the room there and sets *base if a Pod whose
 * stored image (with its address table) is stored_size bytes, using ram_size bytes of RAM, can run
 * there; 0 if not. The kernel copies and relocates the Pod; port_pod_protect then sees its code at
 * *base. The weak default offers none. */
uint32_t port_pod_fast(uint32_t stored_size, uint32_t ram_size, uint8_t **base);

/* 2D drawing in hardware (since interface 0.12). Both draw into an RGB565 surface "stride" pixels
 * wide and "height" rows high, clipped to it, and return once the pixels are written. They return
 * false on a board without 2D hardware; the caller then draws in software. The weak defaults do.
 * port_gfx_fill: a box, vertical gradient from top to bottom colour, alpha 1-255, rounded corners
 * of the given radius (0: square). port_gfx_copy: copies w x h pixels from src to x, y. */
bool port_gfx_fill(uint16_t *dst, uint32_t stride, uint32_t height, int x, int y, int w, int h,
                   uint16_t top, uint16_t bottom, uint8_t alpha, int radius);
bool port_gfx_copy(uint16_t *dst, uint32_t stride, uint32_t height, int x, int y, int w, int h,
                   const uint16_t *src, uint32_t src_stride);

/* Wi-Fi and TLS (since interface 0.13).
 * PORT_SOCK_OPEN_TLS: like PORT_SOCK_OPEN, but the connection is encrypted with TLS (https); the
 * host name is sent to the server. A board without TLS returns PORT_SOCK_ERR.
 * port_wifi_configure: the network name and password from embrin.cfg ([wifi] ssid, password; an
 * empty password for an open network); call before the first port_net_status. On a board with
 * Wi-Fi, port_net_* then report the Wi-Fi link. The weak default ignores it. */
#define PORT_SOCK_OPEN_TLS 5
void port_wifi_configure(const char *ssid, const char *password);
/* True if port_net_* report a wireless link (Home then shows a Wi-Fi symbol instead of the
 * Ethernet one). The weak default says false. */
bool port_net_wireless(void);
/* Wi-Fi settings (since interface 0.13). Each call returns at once; the weak defaults say "no Wi-Fi".
 * port_wifi_scan: starts looking for networks (starts the driver if needed); false without Wi-Fi.
 * port_wifi_results: copies up to "max" networks found, strongest first; returns how many, or -1
 *   while the scan runs (or none was started).
 * port_wifi_join: joins this network now, leaving the one before; an empty ssid leaves it and
 *   joins none (forget). The caller saves the choice in embrin.cfg itself.
 * port_wifi_state: one of PORT_WIFI_*; copies the network's name to "ssid" (33 bytes) and its
 *   signal (0-100) to *signal. */
typedef struct {
    char ssid[33];
    uint8_t signal;  /* 0-100 */
    uint8_t channel;
    uint8_t secure;  /* 1: needs a password */
} port_wifi_network_t;
#define PORT_WIFI_OFF 0        /* no network chosen */
#define PORT_WIFI_NO_MODULE 1  /* no Wi-Fi module answers */
#define PORT_WIFI_SEARCHING 2  /* the chosen network is not in range (yet) */
#define PORT_WIFI_CONNECTING 3 /* joining: checking the password */
#define PORT_WIFI_ADDRESS 4    /* joined, asking the router for an address */
#define PORT_WIFI_CONNECTED 5
#define PORT_WIFI_FAILED 6     /* the last try failed (wrong password?); it tries again */
bool port_wifi_scan(void);
int32_t port_wifi_results(port_wifi_network_t *out, uint32_t max);
bool port_wifi_join(const char *ssid, const char *password);
uint32_t port_wifi_state(char *ssid, uint32_t *signal);

/* Large Pods at full speed (since interface 0.14), for boards whose Pod store cannot be executed
 * from and whose fast RAM is small, but which have fast read-only memory to spare (internal flash).
 * A Pod too large for port_pod_fast is kept there, moved (relocated) for that address:
 * port_pod_rom: the address the Pod of store place "place" (stored_size bytes with its address
 *   table) is kept at, or NULL if the board has no such place for it.
 * port_pod_rom_current: true if the copy there was made from exactly this stored image.
 * port_pod_rom_write: keeps "code" (the image already moved for that address) there and notes
 *   which stored "image" it came from. This may take a second or two.
 * The weak defaults offer none: the Pod then runs as before (port_pod_exec). */
uint8_t *port_pod_rom(uint32_t place, uint32_t stored_size);
bool port_pod_rom_current(uint32_t place, const uint8_t *image, uint32_t stored_size);
bool port_pod_rom_write(uint32_t place, const uint8_t *code, uint32_t stored_size, const uint8_t *image);

#endif
