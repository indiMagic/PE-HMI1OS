/* Movie files (.emv) on a card or drive, for KG_CALL_MEDIA. Plain C, tested on the PC. */
#ifndef EMBRIN_MEDIA_H
#define EMBRIN_MEDIA_H

#include <stdint.h>

/* Opens a source and lists its movies; returns how many, or a KG_ERR_. */
int32_t media_open(uint32_t source);
/* The name of movie number index, or NULL. */
const char *media_name(uint32_t index);
/* Starts reading a movie; returns its size, or a KG_ERR_. */
int32_t media_play(uint32_t index);
int32_t media_read(uint8_t *buffer, uint32_t len);
int32_t media_seek(uint32_t position);
/* Lets go of the source; safe to call when none is open. */
void media_close(void);

#endif
