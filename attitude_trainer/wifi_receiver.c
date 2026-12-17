/*
 * Second-Pico bridge: join the handheld AP, connect to its TCP server, and
 * forward received bytes unchanged to USB serial for the laptop application.
 */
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
#include "pico/types.h"
#include "wifi_module.h"

#define WIFI_CONNECT_TIMEOUT_MS 10000
#define WIFI_RETRY_DELAY_MS 3000
#define TCP_RETRY_DELAY_MS 2000

#define RECEIVER_IP_ADDRESS "192.168.4.2"

static struct tcp_pcb *telemetry_connection;
static uint32_t last_wifi_attempt_ms = 0;
static uint32_t last_tcp_attempt_ms = 0;
static bool wifi_attempted = false;
static bool tcp_attempted = false;

static uint32_t current_time_ms(void) {
    return to_ms_since_boot(get_absolute_time());
}

static bool configure_station_address(void) {
    struct netif *station = &cyw43_state.netif[CYW43_ITF_STA];
    /* The handheld's DHCP service may not assign this station an address. */
    dhcp_stop(station);

    /* Keep receiver and AP on the same /24; reserve .2 for this bridge. */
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
    /* One timer gates retries so a down server does not cause a tight loop. */
    last_tcp_attempt_ms = current_time_ms();
    tcp_attempted = true;
}

static void tcp_connection_error(void *argument, err_t error) {
    (void)argument;
    /* lwIP frees an errored PCB before calling here; clear our stale pointer. */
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
    /* The active PCB is retained so link loss can abort it and retry cleanly. */
    printf("BRIDGE_CONNECTED\n");
    return ERR_OK;
}

static err_t tcp_receive(void *argument, struct tcp_pcb *connection,
                         struct pbuf *packet, err_t error) {
    (void)argument;

    if (packet == NULL) {
        /* The AP closed TCP; release this PCB and retry after the delay. */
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

    /* A TCP packet may span several pbufs; preserve each byte in stream order. */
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

    /* Raw lwIP callbacks run when cyw43_arch_poll services network events. */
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
        /* Association and TCP callbacks are serviced cooperatively in this loop. */
        cyw43_arch_poll();
        uint32_t now_ms = current_time_ms();

        if (cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) !=
            CYW43_LINK_UP) {
            /* A Wi-Fi drop invalidates the old TCP session; reconnect from scratch. */
            if (telemetry_connection != NULL) {
                struct tcp_pcb *connection = telemetry_connection;
                telemetry_connection = NULL;
                tcp_abort(connection);
            }
            tcp_attempted = false;

            if (!wifi_attempted ||
                now_ms - last_wifi_attempt_ms >= WIFI_RETRY_DELAY_MS) {
                /* The SDK call waits up to the configured join timeout. */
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
            /* Wi-Fi is associated; make a separate retrying TCP connection. */
            tcp_attempted = true;
            last_tcp_attempt_ms = now_ms;
            start_tcp_connection();
        }

        cyw43_arch_poll();
        sleep_ms(5);
    }
}
