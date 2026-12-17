#ifndef WIFI_MODULE_H
#define WIFI_MODULE_H

#include <stdbool.h>

/* Handheld access-point endpoint shared with the receiver and host tools. */
#define WIFI_AP_SSID "AttitudeTrainer"
#define WIFI_AP_ADDRESS "192.168.4.1"
#define WIFI_TELEMETRY_PORT 4242

/* Initialize the AP/server; poll regularly to service lwIP and link timeouts. */
bool wifi_module_init(void);
void wifi_module_poll(void);
bool wifi_module_client_connected(void);
/* Send one already newline-terminated telemetry record to the active client. */
bool wifi_module_send_line(const char *line);

#endif
