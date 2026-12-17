#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "lwip/dhcp.h"
#include "lwip/ip_addr.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/tcp.h"
#include "pico/cyw43_arch.h"
#include "pico/stdio.h"
#include "pico/stdlib.h"
#include "wifi_module.h"

#define WIFI_CONNECT_TIMEOUT_MS 10000
#define WIFI_RETRY_DELAY_MS 3000
#define TCP_RETRY_DELAY_MS 2000

#define RECEIVER_IP_ADDRESS "192.168.4.2"

static struct tcp_pcb *telemetry_connection;
static uint32_t last_wifi_attempt_ms;
static uint32_t last_tcp_attempt_ms;
static bool wifi_attempted;
static bool tcp_attempted;

static uint32_t current_time_ms(void) {
    return to_ms_since_boot(get_absolute_time());
}

static bool configure_station_address(void) {
    struct netif *station = &cyw43_state.netif[CYW43_ITF_STA];
    dhcp_stop(station);

    ip4_addr_t address;
    ip4_addr_t netmask;
    ip4_addr_t gateway;
    IP4_ADDR(&address, 192, 168, 4, 2);
    IP4_ADDR(&netmask, 255, 255, 255, 0);
    IP4_ADDR(&gateway, 192, 168, 4, 1);
    netif_set_addr(station, &address, &netmask, &gateway);
    printf("BRIDGE_WIFI_STATIC_IP,%s\n", RECEIVER_IP_ADDRESS);
    return true;
}

static void schedule_tcp_retry(void) {
    last_tcp_attempt_ms = current_time_ms();
    tcp_attempted = true;
}

static void tcp_connection_error(void *argument, err_t error) {
    (void)argument;
    telemetry_connection = NULL;
    schedule_tcp_retry();
    printf("BRIDGE_ERROR,TCP_CONNECTION,%d\n", (int)error);
}

static err_t tcp_connected(void *argument, struct tcp_pcb *connection,
                           err_t error) {
    (void)argument;

    if (error != ERR_OK) {
        telemetry_connection = NULL;
        schedule_tcp_retry();
        printf("BRIDGE_ERROR,TCP_CONNECT,%d\n", (int)error);
        return error;
    }

    telemetry_connection = connection;
    printf("BRIDGE_CONNECTED\n");
    return ERR_OK;
}

static err_t tcp_receive(void *argument, struct tcp_pcb *connection,
                         struct pbuf *packet, err_t error) {
    (void)argument;

    if (packet == NULL) {
        telemetry_connection = NULL;
        schedule_tcp_retry();

        err_t close_error = tcp_close(connection);
        if (close_error != ERR_OK) {
            tcp_abort(connection);
            return ERR_ABRT;
        }

        printf("BRIDGE_DISCONNECTED\n");
        return ERR_OK;
    }

    if (error != ERR_OK) {
        pbuf_free(packet);
        return error;
    }

    for (struct pbuf *part = packet; part != NULL; part = part->next) {
        if (part->len > 0) {
            stdio_put_string((const char *)part->payload, (int)part->len,
                             false, false);
        }
    }

    tcp_recved(connection, packet->tot_len);
    pbuf_free(packet);
    return ERR_OK;
}

static void start_tcp_connection(void) {
    struct tcp_pcb *connection = tcp_new_ip_type(IPADDR_TYPE_V4);
    if (connection == NULL) {
        schedule_tcp_retry();
        printf("BRIDGE_ERROR,TCP_ALLOC_FAILED\n");
        return;
    }

    ip_addr_t server_address;
    IP_ADDR4(&server_address, 192, 168, 4, 1);

    telemetry_connection = connection;
    tcp_arg(connection, NULL);
    tcp_recv(connection, tcp_receive);
    tcp_err(connection, tcp_connection_error);

    err_t error = tcp_connect(connection, &server_address,
                              WIFI_TELEMETRY_PORT, tcp_connected);
    if (error != ERR_OK) {
        telemetry_connection = NULL;
        tcp_abort(connection);
        schedule_tcp_retry();
        printf("BRIDGE_ERROR,TCP_START_FAILED,%d\n", (int)error);
    }
}

int main(void) {
    stdio_init_all();

    if (cyw43_arch_init() != 0) {
        printf("BRIDGE_ERROR,WIFI_INIT_FAILED\n");
        while (true) {
            sleep_ms(1000);
        }
    }

    cyw43_arch_enable_sta_mode();
    if (!configure_station_address()) {
        while (true) {
            sleep_ms(1000);
        }
    }
    printf("BRIDGE_READY,ssid=%s\n", WIFI_AP_SSID);

    while (true) {
        cyw43_arch_poll();
        uint32_t now_ms = current_time_ms();

        if (cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) !=
            CYW43_LINK_UP) {
            if (telemetry_connection != NULL) {
                struct tcp_pcb *connection = telemetry_connection;
                telemetry_connection = NULL;
                tcp_abort(connection);
            }
            tcp_attempted = false;

            if (!wifi_attempted ||
                now_ms - last_wifi_attempt_ms >= WIFI_RETRY_DELAY_MS) {
                wifi_attempted = true;
                last_wifi_attempt_ms = now_ms;
                int error = cyw43_arch_wifi_connect_timeout_ms(
                    WIFI_AP_SSID, NULL, CYW43_AUTH_OPEN,
                    WIFI_CONNECT_TIMEOUT_MS);
                last_wifi_attempt_ms = current_time_ms();

                if (error != 0) {
                    printf("BRIDGE_ERROR,WIFI_CONNECT,%d\n", error);
                } else {
                    printf("BRIDGE_WIFI_CONNECTED\n");
                }
            }
        } else if (telemetry_connection == NULL &&
                   (!tcp_attempted ||
                    now_ms - last_tcp_attempt_ms >= TCP_RETRY_DELAY_MS)) {
            tcp_attempted = true;
            last_tcp_attempt_ms = now_ms;
            start_tcp_connection();
        }

        cyw43_arch_poll();
        sleep_ms(5);
    }
}
