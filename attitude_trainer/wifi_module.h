#ifndef WIFI_MODULE_H
#define WIFI_MODULE_H

#include <stdbool.h>

#define WIFI_AP_SSID "AttitudeTrainer"
#define WIFI_AP_ADDRESS "192.168.4.1"
#define WIFI_TELEMETRY_PORT 4242

bool wifi_module_init(void);
void wifi_module_poll(void);
bool wifi_module_client_connected(void);
bool wifi_module_send_line(const char *line);

#endif
