/* TLS 1.2 client over a Wi-Fi module socket (tls.c). Only the wifi task calls these; one
 * connection at a time. */
#ifndef PE_HMI1_TLS_H
#define PE_HMI1_TLS_H

#include <stdbool.h>
#include <stdint.h>

/* Runs the handshake on the connected socket "fd" (waits, up to 20 s); true if it worked. */
bool tls_open(const char *host, int fd);
/* True while a TLS connection is open (the only one). */
bool tls_busy(void);
/* Bytes taken (0: try again), or negative on an error. */
int tls_write(const void *buf, uint32_t len);
/* Bytes read (0: none yet), or -1 when the server has closed or on an error. */
int tls_read(void *buf, uint32_t room);
void tls_close(void);
/* Timing samples for the random generator (the moment of each Wi-Fi interrupt). */
void wifi_entropy(uint32_t sample);

#endif
