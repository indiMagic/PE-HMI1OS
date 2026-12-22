/* Wi-Fi (GT202 / QCA4002) for the PE-HMI1: the network calls of the driver interface. */
#ifndef WIFI_H
#define WIFI_H

#include <stdbool.h>
#include <stdint.h>

#include "embrin/port.h"

/* port_sock operation for a TLS connection (the module does the TLS); see PORT_SOCK_OPEN_TLS. */
#ifdef PORT_SOCK_OPEN_TLS
#define WIFI_SOCK_OPEN_TLS PORT_SOCK_OPEN_TLS
#else
#define WIFI_SOCK_OPEN_TLS 5
#endif

void wifi_configure(const char *ssid, const char *password);
void wifi_configure_address(bool dhcp, uint32_t ip, uint32_t mask, uint32_t gateway, uint32_t dns);
bool wifi_enabled(void);
bool wifi_status(port_net_t *out);
uint32_t wifi_time(void);
int32_t wifi_sock(uint32_t op, int32_t handle, void *buf, uint32_t len, uint32_t arg);
bool wifi_scan_start(void);
int32_t wifi_results(port_wifi_network_t *out, uint32_t max);
bool wifi_join(const char *ssid, const char *password);
uint32_t wifi_state(char *ssid, uint32_t *signal);
void wifi_close_all(void);

#endif
