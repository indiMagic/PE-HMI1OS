/* Native ARM system call stubs, linked into every Pod. */
#include <string.h>

#include "embrin/kgate.h"

#define KG_STR2(x) #x
#define KG_STR(x) KG_STR2(x)

static inline uint32_t kg_call(uint32_t number, uint32_t a0, uint32_t a1)
{
    register uint32_t r0 __asm__("r0") = a0;
    register uint32_t r1 __asm__("r1") = a1;
    register uint32_t r12 __asm__("r12") = number;

    __asm__ volatile("svc #" KG_STR(KG_SVC) : "+r"(r0) : "r"(r1), "r"(r12) : "memory");
    return r0;
}

uint32_t kg_version(void)        { return kg_call(KG_CALL_VERSION, 0, 0); }
uint32_t kg_time_ms(void)        { return kg_call(KG_CALL_TIME_MS, 0, 0); }
void kg_sleep_ms(uint32_t ms)    { (void)kg_call(KG_CALL_SLEEP_MS, ms, 0); }

int32_t kg_log(const char *text, uint32_t len)
{
    return (int32_t)kg_call(KG_CALL_LOG, (uint32_t)text, len);
}

_Noreturn void kg_exit(int32_t code)
{
    (void)kg_call(KG_CALL_EXIT, (uint32_t)code, 0);
    for (;;) {
    }
}

uint32_t kg_screen_size(void)    { return kg_call(KG_CALL_SCREEN_SIZE, 0, 0); }

int32_t kg_fill_rect(int x, int y, int w, int h, uint16_t color)
{
    const kg_draw_t d = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, color, 0, 0};

    return (int32_t)kg_call(KG_CALL_FILL, (uint32_t)&d, 0);
}

int32_t kg_draw_text(int x, int y, const char *text, uint32_t len, uint16_t color)
{
    const kg_draw_t d = {(int16_t)x, (int16_t)y, 0, 0, color, (uint16_t)len, (uint32_t)text};

    return (int32_t)kg_call(KG_CALL_TEXT, (uint32_t)&d, 0);
}

int32_t kg_draw_text_small(int x, int y, const char *text, uint32_t len, uint16_t color)
{
    const kg_draw_t d = {(int16_t)x, (int16_t)y, 0, 0, color, (uint16_t)len, (uint32_t)text};

    return (int32_t)kg_call(KG_CALL_TEXT_SMALL, (uint32_t)&d, 0);
}

uint32_t kg_touch(void)          { return kg_call(KG_CALL_TOUCH, 0, 0); }

int32_t kg_sensor(uint32_t id, void *out)
{
    return (int32_t)kg_call(KG_CALL_SENSOR, id, (uint32_t)out);
}

int32_t kg_blit(int x, int y, int w, int h, const uint16_t *pixels, int stride)
{
    const kg_blit_t b = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, (uint16_t)stride, 0,
                         (uint32_t)pixels};

    return (int32_t)kg_call(KG_CALL_BLIT, (uint32_t)&b, 0);
}

static int32_t io(uint32_t op, uint32_t channel, uint32_t arg, const void *tx, uint32_t tx_len,
                  void *rx, uint32_t rx_len)
{
    const kg_io_t r = {op, channel, arg, (uint32_t)tx, tx_len, (uint32_t)rx, rx_len};

    return (int32_t)kg_call(KG_CALL_IO, (uint32_t)&r, 0);
}

int32_t kg_serial_write(const void *data, uint32_t len)
{
    return io(KG_IO_SERIAL_WRITE, 0, 0, data, len, 0, 0);
}

int32_t kg_serial_read(void *data, uint32_t room)
{
    return io(KG_IO_SERIAL_READ, 0, 0, 0, 0, data, room);
}

int32_t kg_i2c(uint32_t address, const void *tx, uint32_t tx_len, void *rx, uint32_t rx_len)
{
    return io(KG_IO_I2C, address, 0, tx, tx_len, rx, rx_len);
}

int32_t kg_spi(const void *tx, void *rx, uint32_t len)
{
    return io(KG_IO_SPI, 0, 0, tx, len, rx, len);
}

int32_t kg_can_send(uint32_t id, const void *data, uint32_t len)
{
    return io(KG_IO_CAN_SEND, 0, id, data, len, 0, 0);
}

int32_t kg_can_receive(uint32_t *id, uint8_t data[8])
{
    uint8_t frame[12];
    const int32_t len = io(KG_IO_CAN_RECEIVE, 0, 0, 0, 0, frame, sizeof frame);

    if (len >= 0) {
        memcpy(id, frame, 4);
        memcpy(data, frame + 4, (uint32_t)len);
    }
    return len;
}

int32_t kg_pwm(uint32_t channel, uint32_t hz, uint32_t permille)
{
    return io(KG_IO_PWM, channel, hz, 0, 0, 0, permille);
}

int32_t kg_adc_mv(uint32_t channel)
{
    return io(KG_IO_ADC, channel, 0, 0, 0, 0, 0);
}

int32_t kg_gpio_write(uint32_t channel, int level)
{
    return io(KG_IO_GPIO_WRITE, channel, level != 0, 0, 0, 0, 0);
}

int32_t kg_gpio_read(uint32_t channel)
{
    return io(KG_IO_GPIO_READ, channel, 0, 0, 0, 0, 0);
}

static int32_t file(uint32_t op, const char *name, uint32_t offset, const void *buf, uint32_t len)
{
    const kg_file_t r = {op, (uint32_t)name, name != 0 ? (uint32_t)strlen(name) : 0U, offset,
                         (uint32_t)buf, len};

    return (int32_t)kg_call(KG_CALL_FILE, (uint32_t)&r, 0);
}

int32_t kg_file_read(const char *name, uint32_t offset, void *buffer, uint32_t len)
{
    return file(KG_FILE_READ, name, offset, buffer, len);
}

int32_t kg_file_write(const char *name, uint32_t offset, const void *data, uint32_t len)
{
    return file(KG_FILE_WRITE, name, offset, data, len);
}

int32_t kg_file_save(const char *name, const void *data, uint32_t len)
{
    return file(KG_FILE_SAVE, name, 0, data, len);
}

int32_t kg_file_size(const char *name)
{
    return file(KG_FILE_SIZE, name, 0, 0, 0);
}

int32_t kg_file_remove(const char *name)
{
    return file(KG_FILE_REMOVE, name, 0, 0, 0);
}

int32_t kg_file_list(uint32_t index, char name[KG_FILE_NAME_MAX + 1U])
{
    return file(KG_FILE_LIST, 0, index, name, KG_FILE_NAME_MAX + 1U);
}

int32_t kg_file_room(void)
{
    return file(KG_FILE_ROOM, 0, 0, 0, 0);
}

void *kg_big_memory(uint32_t *size)
{
    return (void *)kg_call(KG_CALL_BIG_MEMORY, (uint32_t)size, 0);
}

static int32_t media(uint32_t op, uint32_t index, void *buf, uint32_t len)
{
    const kg_media_t r = {op, index, (uint32_t)buf, len};

    return (int32_t)kg_call(KG_CALL_MEDIA, (uint32_t)&r, 0);
}

int32_t kg_media_open(uint32_t source) { return media(KG_MEDIA_OPEN, source, 0, 0); }

int32_t kg_media_name(uint32_t index, char name[KG_MEDIA_NAME_MAX + 1U])
{
    return media(KG_MEDIA_NAME, index, name, KG_MEDIA_NAME_MAX + 1U);
}

int32_t kg_media_play(uint32_t index) { return media(KG_MEDIA_PLAY, index, 0, 0); }
int32_t kg_media_read(void *buffer, uint32_t len) { return media(KG_MEDIA_READ, 0, buffer, len); }
int32_t kg_media_seek(uint32_t position) { return media(KG_MEDIA_SEEK, position, 0, 0); }
int32_t kg_media_close(void) { return media(KG_MEDIA_CLOSE, 0, 0, 0); }

static int32_t audio(uint32_t op, const void *buf, uint32_t count)
{
    const kg_audio_t r = {op, (uint32_t)buf, count};

    return (int32_t)kg_call(KG_CALL_AUDIO, (uint32_t)&r, 0);
}

int32_t kg_audio_start(uint32_t rate) { return audio(KG_AUDIO_START, 0, rate); }

int32_t kg_audio_write(const int16_t *samples, uint32_t frames)
{
    return audio(KG_AUDIO_WRITE, samples, frames);
}

int32_t kg_audio_played(void) { return audio(KG_AUDIO_PLAYED, 0, 0); }
int32_t kg_audio_pause(int paused) { return audio(KG_AUDIO_PAUSE, 0, paused != 0); }
int32_t kg_audio_volume(uint32_t percent) { return audio(KG_AUDIO_VOLUME, 0, percent); }
int32_t kg_audio_stop(void) { return audio(KG_AUDIO_STOP, 0, 0); }

int32_t kg_net_status(kg_net_t *out) { return (int32_t)kg_call(KG_CALL_NET, (uint32_t)out, 0); }

int32_t kg_config(uint32_t op, void *buf, uint32_t len, uint32_t arg)
{
    const kg_config_t r = {op, (uint32_t)buf, len, arg};

    return (int32_t)kg_call(KG_CALL_CONFIG, (uint32_t)&r, 0);
}

int32_t kg_wifi(uint32_t op, void *buf, uint32_t len)
{
    const kg_wifi_t r = {op, (uint32_t)buf, len, 0};

    return (int32_t)kg_call(KG_CALL_WIFI, (uint32_t)&r, 0);
}

int32_t kg_random(void *buf, uint32_t len) { return (int32_t)kg_call(KG_CALL_RANDOM, (uint32_t)buf, len); }

int32_t kg_sock(uint32_t op, int32_t handle, void *buf, uint32_t len, uint32_t arg)
{
    const kg_sock_t r = {op, handle, (uint32_t)buf, len, arg};

    return (int32_t)kg_call(KG_CALL_SOCK, (uint32_t)&r, 0);
}

int32_t kg_screen_full(int on) { return (int32_t)kg_call(KG_CALL_SCREEN_FULL, (uint32_t)on, 0); }

int32_t kg_picture(const void *jpeg, uint32_t len, int x, int y)
{
    const kg_picture_t r = {(uint32_t)jpeg, len, (int16_t)x, (int16_t)y};

    return (int32_t)kg_call(KG_CALL_PICTURE, (uint32_t)&r, 0);
}
