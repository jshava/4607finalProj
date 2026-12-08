/*
 * Adapted from the MicroPython DHCP server.
 *
 * The MIT License (MIT)
 * Copyright (c) 2018-2019 Damien P. George
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include <stdio.h>
#include <stddef.h>
#include <string.h>

#include "cyw43_config.h"
#include "dhcpserver.h"
#include "lwip/ip.h"
#include "lwip/udp.h"

#define DHCPDISCOVER 1
#define DHCPOFFER 2
#define DHCPREQUEST 3
#define DHCPACK 5

#define DHCP_OPT_SUBNET_MASK 1
#define DHCP_OPT_ROUTER 3
#define DHCP_OPT_DNS 6
#define DHCP_OPT_PAD 0
#define DHCP_OPT_REQUESTED_IP 50
#define DHCP_OPT_IP_LEASE_TIME 51
#define DHCP_OPT_MSG_TYPE 53
#define DHCP_OPT_SERVER_ID 54
#define DHCP_OPT_END 255

#define PORT_DHCP_SERVER 67
#define PORT_DHCP_CLIENT 68
#define DEFAULT_LEASE_TIME_S (24 * 60 * 60)
#define DHCP_MIN_MESSAGE_SIZE 300
#define MAC_LEN 6

typedef struct {
    uint8_t op;
    uint8_t htype;
    uint8_t hlen;
    uint8_t hops;
    uint32_t xid;
    uint16_t secs;
    uint16_t flags;
    uint8_t ciaddr[4];
    uint8_t yiaddr[4];
    uint8_t siaddr[4];
    uint8_t giaddr[4];
    uint8_t chaddr[16];
    uint8_t sname[64];
    uint8_t file[128];
    uint8_t options[312];
} dhcp_message_t;

static uint8_t *find_option(uint8_t *options, size_t options_length,
                            uint8_t code) {
    for (size_t offset = 0; offset < options_length;) {
        if (options[offset] == DHCP_OPT_END) {
            return NULL;
        }
        if (options[offset] == DHCP_OPT_PAD) {
            ++offset;
            continue;
        }
        if (offset + 1 >= options_length ||
            offset + 2 + options[offset + 1] > options_length) {
            return NULL;
        }
        if (options[offset] == code) {
            return &options[offset];
        }
        offset += 2 + options[offset + 1];
    }
    return NULL;
}

static void write_option(uint8_t **options, uint8_t code, size_t length,
                         const void *value) {
    uint8_t *option = *options;
    *option++ = code;
    *option++ = (uint8_t)length;
    memcpy(option, value, length);
    *options = option + length;
}

static void write_option_u8(uint8_t **options, uint8_t code, uint8_t value) {
    uint8_t *option = *options;
    *option++ = code;
    *option++ = 1;
    *option++ = value;
    *options = option;
}

static void write_option_u32(uint8_t **options, uint8_t code, uint32_t value) {
    uint8_t *option = *options;
    *option++ = code;
    *option++ = 4;
    *option++ = (uint8_t)(value >> 24);
    *option++ = (uint8_t)(value >> 16);
    *option++ = (uint8_t)(value >> 8);
    *option++ = (uint8_t)value;
    *options = option;
}

static err_t send_dhcp_message(struct udp_pcb *udp, struct netif *interface,
                               const void *message, size_t length) {
    struct pbuf *packet = pbuf_alloc(PBUF_TRANSPORT, (u16_t)length, PBUF_RAM);
    if (packet == NULL) {
        return ERR_MEM;
    }

    memcpy(packet->payload, message, length);
    ip_addr_t destination;
    IP_ADDR4(&destination, 255, 255, 255, 255);
    err_t error = udp_sendto_if(udp, packet, &destination, PORT_DHCP_CLIENT,
                                interface);
    pbuf_free(packet);
    return error;
}

static void process_dhcp_message(void *argument, struct udp_pcb *udp,
                                 struct pbuf *packet,
                                 const ip_addr_t *source_address,
                                 u16_t source_port) {
    dhcp_server_t *server = argument;
    (void)source_address;

    dhcp_message_t message = {0};
    const size_t minimum_size = 243;
    size_t received_length = pbuf_copy_partial(packet, &message,
                                               sizeof(message), 0);
    if (source_port != PORT_DHCP_CLIENT || packet->tot_len < minimum_size ||
        received_length < minimum_size || message.op != 1 ||
        memcmp(message.options, "\x63\x82\x53\x63", 4) != 0) {
        pbuf_free(packet);
        return;
    }

    message.op = DHCPOFFER;
    memcpy(message.yiaddr, &ip4_addr_get_u32(ip_2_ip4(&server->ip)), 4);

    uint8_t *options = message.options + 4;
    size_t options_length = received_length -
        offsetof(dhcp_message_t, options) - 4;
    uint8_t *message_type = find_option(options, options_length,
                                        DHCP_OPT_MSG_TYPE);
    if (message_type == NULL || message_type[1] != 1) {
        pbuf_free(packet);
        return;
    }

    uint8_t offered_address = 0;
    if (message_type[2] == DHCPDISCOVER) {
        int lease_index = DHCPS_MAX_IP;
        uint32_t now_ms = cyw43_hal_ticks_ms();
        for (int i = 0; i < DHCPS_MAX_IP; ++i) {
            if (memcmp(server->lease[i].mac, message.chaddr, MAC_LEN) == 0) {
                lease_index = i;
                break;
            }

            if (lease_index == DHCPS_MAX_IP &&
                memcmp(server->lease[i].mac, "\0\0\0\0\0\0", MAC_LEN) == 0) {
                lease_index = i;
            }

            uint32_t expiry = ((uint32_t)server->lease[i].expiry << 16) | 0xffff;
            if (server->lease[i].expiry != 0 &&
                (int32_t)(expiry - now_ms) < 0) {
                memset(server->lease[i].mac, 0, MAC_LEN);
                lease_index = i;
            }
        }

        if (lease_index == DHCPS_MAX_IP) {
            pbuf_free(packet);
            return;
        }
        offered_address = (uint8_t)lease_index;
        message.op = DHCPOFFER;
    } else if (message_type[2] == DHCPREQUEST) {
        uint8_t *requested_ip = find_option(options, options_length,
                                            DHCP_OPT_REQUESTED_IP);
        if (requested_ip == NULL || requested_ip[1] != 4 ||
            memcmp(requested_ip + 2, &ip4_addr_get_u32(ip_2_ip4(&server->ip)), 3) != 0) {
            pbuf_free(packet);
            return;
        }

        offered_address = (uint8_t)(requested_ip[5] - DHCPS_BASE_IP);
        if (offered_address >= DHCPS_MAX_IP) {
            pbuf_free(packet);
            return;
        }

        dhcp_server_lease_t *lease = &server->lease[offered_address];
        if (memcmp(lease->mac, message.chaddr, MAC_LEN) != 0 &&
            memcmp(lease->mac, "\0\0\0\0\0\0", MAC_LEN) != 0) {
            pbuf_free(packet);
            return;
        }
        memcpy(lease->mac, message.chaddr, MAC_LEN);
        lease->expiry = (uint16_t)((cyw43_hal_ticks_ms() +
                                    DEFAULT_LEASE_TIME_S * 1000) >> 16);
        message.op = DHCPACK;
    } else {
        pbuf_free(packet);
        return;
    }

    message.yiaddr[3] = (uint8_t)(DHCPS_BASE_IP + offered_address);
    uint8_t *reply_options = message.options + 4;
    write_option_u8(&reply_options, DHCP_OPT_MSG_TYPE,
                    message.op == DHCPOFFER ? DHCPOFFER : DHCPACK);
    write_option(&reply_options, DHCP_OPT_SERVER_ID, 4,
                 &ip4_addr_get_u32(ip_2_ip4(&server->ip)));
    write_option(&reply_options, DHCP_OPT_SUBNET_MASK, 4,
                 &ip4_addr_get_u32(ip_2_ip4(&server->netmask)));
    write_option(&reply_options, DHCP_OPT_ROUTER, 4,
                 &ip4_addr_get_u32(ip_2_ip4(&server->ip)));
    write_option(&reply_options, DHCP_OPT_DNS, 4,
                 &ip4_addr_get_u32(ip_2_ip4(&server->ip)));
    write_option_u32(&reply_options, DHCP_OPT_IP_LEASE_TIME,
                     DEFAULT_LEASE_TIME_S);
    *reply_options++ = DHCP_OPT_END;

    size_t reply_length = (size_t)(reply_options - (uint8_t *)&message);
    if (reply_length < DHCP_MIN_MESSAGE_SIZE) {
        reply_length = DHCP_MIN_MESSAGE_SIZE;
    }

    struct netif *interface = ip_current_input_netif();
    err_t error = send_dhcp_message(
        udp, interface, &message, reply_length);
    if (error != ERR_OK) {
        printf("DHCP_ERROR,REPLY_FAILED,%d\n", error);
    }
    pbuf_free(packet);
}

bool dhcp_server_init(dhcp_server_t *server, struct netif *interface,
                      ip_addr_t *ip, ip_addr_t *netmask) {
    ip_addr_copy(server->ip, *ip);
    ip_addr_copy(server->netmask, *netmask);
    memset(server->lease, 0, sizeof(server->lease));
    server->udp = udp_new();
    if (server->udp == NULL) {
        return false;
    }

    udp_recv(server->udp, process_dhcp_message, server);
    if (udp_bind(server->udp, IP_ANY_TYPE, PORT_DHCP_SERVER) != ERR_OK) {
        udp_remove(server->udp);
        server->udp = NULL;
        return false;
    }

    if (interface != NULL) {
        udp_bind_netif(server->udp, interface);
    }
    return true;
}

void dhcp_server_deinit(dhcp_server_t *server) {
    if (server->udp != NULL) {
        udp_remove(server->udp);
        server->udp = NULL;
    }
}
