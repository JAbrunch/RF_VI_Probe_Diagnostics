#include "rf_network.h"
#include <string.h>
#include "lwip/arch.h"
#include "platform.h"
#include "platform_config.h"
#include "lwip/init.h"
#include "lwip/tcp.h"
#include "lwip/priv/tcp_priv.h"
#include "lwip/dhcp.h"
#include "netif/xadapter.h"

// Deliberately targets the uploaded Vitis 2025.1 SDT standalone platform.
#ifndef SDT
#error "Build against the SDT standalone platform; legacy interrupt setup is unsupported."
#endif
extern volatile int TcpFastTmrFlag, TcpSlowTmrFlag;
static struct netif interface;
struct netif *echo_netif = &interface; // name required by copied platform.c
static struct tcp_pcb *data_client, *control_client;
static int lost;
static char rx_line[128], command[128];
static u32 rx_used;
static int command_ready;
static char reply[768];
static u32 reply_length;
static u32 frame_offset;

/*-----------------------------------------------*/

// Connection callbacks: clear state when a client disconnects
static void data_error(void *arg, err_t err) {
    (void)arg;
    (void)err;
    data_client = NULL;
    frame_offset = 0;
    lost = 1;
}

static void control_error(void *arg, err_t err) {
    (void)arg;
    (void)err;
    control_client = NULL;
    rx_used = 0;
    command_ready = 0;
    reply_length = 0;
}
/*-----------------------------------------------*/

// Receive callbacks: collect one command line at a time
static err_t data_rx(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err) {
    (void)arg;
    (void)err;
    if (!p) {
        tcp_abort(pcb);
        data_error(NULL, ERR_CLSD);
        return ERR_ABRT;
    }
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}

static err_t control_rx(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err) {
    u16_t i;
    (void)arg;
    (void)err;
    if (!p) {
        tcp_abort(pcb);
        control_error(NULL, ERR_CLSD);
        return ERR_ABRT;
    }
    for (i = 0; i < p->tot_len; i++) {
        char c = (char)pbuf_get_at(p, i);
        // One outstanding request per connection, enforced by host client.
        if (command_ready || reply_length || rx_used >= sizeof(rx_line) - 1) {
            pbuf_free(p);
            tcp_abort(pcb);
            control_error(NULL, ERR_VAL);
            return ERR_ABRT;
        }
        if (c == '\n') {
            rx_line[rx_used] = 0;
            memcpy(command, rx_line, rx_used + 1);
            command_ready = 1;
            rx_used = 0;
        } else if (c != '\r') {
            rx_line[rx_used++] = c;
        }
    }
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}
/*-----------------------------------------------*/

// Accept one client for each TCP connection
static err_t accept_data(void *arg, struct tcp_pcb *pcb, err_t err) {
    (void)arg;
    (void)err;
    if (data_client || lost) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    data_client = pcb;
    frame_offset = 0;
    tcp_nagle_disable(pcb);
    tcp_err(pcb, data_error);
    tcp_recv(pcb, data_rx);
    return ERR_OK;
}

static err_t accept_control(void *arg, struct tcp_pcb *pcb, err_t err) {
    (void)arg;
    (void)err;
    if (control_client) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    control_client = pcb;
    rx_used = 0;
    command_ready = 0;
    reply_length = 0;
    tcp_nagle_disable(pcb);
    tcp_err(pcb, control_error);
    tcp_recv(pcb, control_rx);
    return ERR_OK;
}
/*-----------------------------------------------*/

// Network setup: static IPv4 and separate command/data listeners
static int listen_port(u16_t port, tcp_accept_fn accept) {
    struct tcp_pcb *p = tcp_new_ip_type(IPADDR_TYPE_V4), *listener;
    if (!p) {
        return -1;
    }
    if (tcp_bind(p, IP_ADDR_ANY, port) != ERR_OK) {
        tcp_abort(p);
        return -1;
    }
    listener = tcp_listen(p);
    if (!listener) {
        tcp_abort(p);
        return -1;
    }
    tcp_accept(listener, accept);
    return 0;
}

int rf_network_init(void) {
    ip_addr_t ip, mask, gateway;
    unsigned char mac[] = {0x02, 0x0a, 0x35, 0x00, 0x01, 0x02};
    IP4_ADDR(&ip, 192, 168, 1, 10);
    IP4_ADDR(&mask, 255, 255, 255, 0);
    IP4_ADDR(&gateway, 0, 0, 0, 0);
    init_platform();
    lwip_init();
    if (!xemac_add(echo_netif, &ip, &mask, &gateway, mac, PLATFORM_EMAC_BASEADDR)) {
        return -1;
    }
    netif_set_default(echo_netif);
    netif_set_up(echo_netif);
    // Static address intentionally skips DHCP waiting on the direct cable.
    return listen_port(7000, accept_control) || listen_port(7001, accept_data);
}
/*-----------------------------------------------*/

// Service timers, received packets, and pending command replies
void rf_network_poll(void) {
    if (TcpFastTmrFlag) {
        TcpFastTmrFlag = 0;
        tcp_fasttmr();
    }
    if (TcpSlowTmrFlag) {
        TcpSlowTmrFlag = 0;
        tcp_slowtmr();
    }
    xemacif_input(echo_netif);
    if (control_client && reply_length && tcp_sndbuf(control_client) >= reply_length) {
        if (tcp_write(control_client, reply, (u16_t)reply_length, TCP_WRITE_FLAG_COPY) == ERR_OK) {
            reply_length = 0;
            tcp_output(control_client);
        }
    }
}
/*-----------------------------------------------*/

// Application interface: connection state and command exchange
int rf_data_connected(void) {
    return data_client != NULL;
}

int rf_data_was_lost(void) {
    int r = lost;
    lost = 0;
    return r;
}

int rf_control_take(char *line, u32 capacity) {
    if (!command_ready || strlen(command) >= capacity) {
        return 0;
    }
    strcpy(line, command);
    command_ready = 0;
    return 1;
}

int rf_control_reply(const char *line) {
    size_t n = strlen(line);
    if (!control_client || reply_length || n + 1 >= sizeof(reply)) {
        return -1;
    }
    memcpy(reply, line, n);
    reply[n] = '\n';
    reply_length = (u32)n + 1;
    return 0;
}
/*-----------------------------------------------*/

// Copy at most 4096 bytes per pass so acquisition and commands can progress
int rf_send_block(const u8 *header, const u8 *payload, u32 length) {
    u32 offset, available, n;
    const u8 *p;
    err_t err;
    if (!data_client) {
        return 0;
    }
    available = tcp_sndbuf(data_client);
    if (!available) {
        return 0;
    }
    if (frame_offset < 64) {
        p = header + frame_offset;
        n = 64 - frame_offset;
    } else {
        offset = frame_offset - 64;
        p = payload + offset;
        n = length - offset;
    }
    if (n > available) {
        n = available;
    }
    if (n > 4096) {
        n = 4096; // bounded work per main-loop pass
    }
    err = tcp_write(data_client, p, (u16_t)n, TCP_WRITE_FLAG_COPY);
    if (err == ERR_MEM) {
        return 0;
    }
    if (err != ERR_OK) {
        struct tcp_pcb *old = data_client;
        data_client = NULL;
        tcp_abort(old);
        data_error(NULL, err);
        return 0;
    }
    frame_offset += n;
    tcp_output(data_client);
    if (frame_offset == length + 64) {
        frame_offset = 0;
        return 1;
    }
    return 0;
}
