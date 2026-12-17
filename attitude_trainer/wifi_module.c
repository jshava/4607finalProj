#include "wifi_module.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "dhcpserver.h"
#include "lwip/ip4_addr.h"
#include "lwip/pbuf.h"
#include "lwip/tcp.h"

#define WIFI_CLIENT_ACK_TIMEOUT_MS 5000

static struct tcp_pcb *tcp_client;
static bool cyw43_initialized;
static dhcp_server_t dhcp_server;
static bool dhcp_server_initialized;
static uint32_t last_client_ack_ms;

static void tcp_client_error(void *argument, err_t error) {
    (void)argument;
    (void)error;
    tcp_client = NULL;
}

static err_t tcp_client_sent(void *argument, struct tcp_pcb *connection,
                             u16_t length) {
    (void)argument;
    (void)length;

    if (connection == tcp_client) {
        last_client_ack_ms = to_ms_since_boot(get_absolute_time());
    }
    return ERR_OK;
}

static err_t tcp_client_receive(void *argument, struct tcp_pcb *connection,
                                struct pbuf *packet, err_t error) {
    (void)argument;

    if (packet == NULL) {
        tcp_client = NULL;
        err_t close_error = tcp_close(connection);
        if (close_error != ERR_OK) {
            tcp_abort(connection);
            return ERR_ABRT;
        }
        return ERR_OK;
    }

    if (error != ERR_OK) {
        pbuf_free(packet);
        return error;
    }

    tcp_recved(connection, packet->tot_len);
    pbuf_free(packet);
    return ERR_OK;
}

static err_t tcp_client_connected(void *argument, struct tcp_pcb *connection,
                                  err_t error) {
    (void)argument;

    if (error != ERR_OK || connection == NULL) {
        return ERR_VAL;
    }

    if (tcp_client != NULL) {
        tcp_abort(connection);
        return ERR_ABRT;
    }

    tcp_client = connection;
    last_client_ack_ms = to_ms_since_boot(get_absolute_time());
    tcp_arg(connection, NULL);
    tcp_recv(connection, tcp_client_receive);
    tcp_sent(connection, tcp_client_sent);
    tcp_err(connection, tcp_client_error);
    printf("WIFI_CLIENT_CONNECTED\n");
    return ERR_OK;
}

static void wifi_module_shutdown(void) {
    if (dhcp_server_initialized) {
        dhcp_server_deinit(&dhcp_server);
        dhcp_server_initialized = false;
    }
    if (cyw43_initialized) {
        cyw43_arch_disable_ap_mode();
        cyw43_arch_deinit();
        cyw43_initialized = false;
    }
}

bool wifi_module_init(void) {
    if (cyw43_arch_init() != 0) {
        printf("WIFI_ERROR,INIT_FAILED\n");
        return false;
    }
    cyw43_initialized = true;

    // The local demo network is open; it carries telemetry only and has no internet access.
    cyw43_arch_enable_ap_mode(WIFI_AP_SSID, NULL, CYW43_AUTH_OPEN);

    #if LWIP_IPV6
    #define IP4(x) ((x).u_addr.ip4)
    #else
    #define IP4(x) (x)
    #endif
    ip_addr_t gateway;
    ip_addr_t netmask;
    IP4(gateway).addr = PP_HTONL(CYW43_DEFAULT_IP_AP_ADDRESS);
    IP4(netmask).addr = PP_HTONL(CYW43_DEFAULT_IP_MASK);
    #undef IP4

    if (!dhcp_server_init(&dhcp_server,
                          &cyw43_state.netif[CYW43_ITF_AP],
                          &gateway, &netmask)) {
        printf("WIFI_ERROR,DHCP_START_FAILED\n");
        wifi_module_shutdown();
        return false;
    }
    dhcp_server_initialized = true;

    struct tcp_pcb *listener = tcp_new_ip_type(IPADDR_TYPE_V4);
    if (listener == NULL) {
        printf("WIFI_ERROR,TCP_ALLOC_FAILED\n");
        wifi_module_shutdown();
        return false;
    }

    err_t error = tcp_bind(listener, IP_ADDR_ANY, WIFI_TELEMETRY_PORT);
    if (error != ERR_OK) {
        tcp_close(listener);
        printf("WIFI_ERROR,TCP_BIND_FAILED,%d\n", error);
        wifi_module_shutdown();
        return false;
    }

    err_t listen_error;
    struct tcp_pcb *listening = tcp_listen_with_backlog_and_err(
        listener, 1, &listen_error);
    if (listening == NULL) {
        tcp_close(listener);
        printf("WIFI_ERROR,TCP_LISTEN_FAILED,%d\n", listen_error);
        wifi_module_shutdown();
        return false;
    }

    tcp_accept(listening, tcp_client_connected);
    printf("WIFI_READY,ssid=%s,ip=%s,port=%u\n",
           WIFI_AP_SSID, WIFI_AP_ADDRESS, (unsigned)WIFI_TELEMETRY_PORT);
    return true;
}

void wifi_module_poll(void) {
    if (!cyw43_initialized) {
        return;
    }

    cyw43_arch_poll();
    uint32_t now_ms = to_ms_since_boot(get_absolute_time());
    if (tcp_client != NULL &&
        now_ms - last_client_ack_ms >= WIFI_CLIENT_ACK_TIMEOUT_MS) {
        struct tcp_pcb *stale_client = tcp_client;
        tcp_client = NULL;
        printf("WIFI_CLIENT_TIMEOUT\n");
        tcp_abort(stale_client);
    }
}

bool wifi_module_client_connected(void) {
    return tcp_client != NULL;
}

bool wifi_module_send_line(const char *line) {
    if (tcp_client == NULL || line == NULL) {
        return false;
    }

    size_t line_length = strlen(line);
    if (line_length == 0 || line_length > UINT16_MAX ||
        line_length > tcp_sndbuf(tcp_client)) {
        return false;
    }

    err_t error = tcp_write(tcp_client, line, (u16_t)line_length,
                            TCP_WRITE_FLAG_COPY);
    if (error != ERR_OK) {
        return false;
    }

    return tcp_output(tcp_client) == ERR_OK;
}
