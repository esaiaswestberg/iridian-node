#include "net.h"

#include <string.h>

#include "lwip/dhcp.h"
#include "lwip/etharp.h"
#include "lwip/igmp.h"
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/timeouts.h"
#include "lwip/udp.h"
#include "netif/ethernet.h"

#define RESET_WAIT_MS  200     // from the end of reset until the chip is ready
#define RETRY_MS       1000
#define LINK_CHECK_MS  250
#define FALLBACK_MS    15000   // without an address this long: use a fixed one
#define FRAMES_PER_POLL 16

enum chip_state { CHIP_OFF, CHIP_STARTING, CHIP_RUNNING };

static const struct net_hw *hw;
static struct node *node;
static struct w5500 chip;
static struct netif netif;
static struct udp_pcb *artnet_pcb, *sacn_pcb;
static enum chip_state state;
static uint32_t now, next_ms, no_address_since;
static uint16_t joined[DMX_NUM_PORTS];   // sACN universe; 0 = none

// lwIP's clock.
uint32_t sys_now(void) { return now; }

// --- Between lwIP and the chip ---

static err_t link_output(struct netif *nif, struct pbuf *p) {
    (void)nif;
    // LWIP_NETIF_TX_SINGLE_PBUF: the frame is in one piece.
    if (state != CHIP_RUNNING || p->len != p->tot_len) return ERR_IF;
    return w5500_send(&chip, p->payload, p->len) ? ERR_OK : ERR_IF;
}

static err_t group_filter(struct netif *nif, const ip4_addr_t *group,
                          enum netif_mac_filter_action action) {
    (void)nif;
    uint8_t mac[6] = {0x01, 0x00, 0x5E, ip4_addr2(group) & 0x7F, ip4_addr3(group),
                      ip4_addr4(group)};
    return w5500_group(&chip, mac, action == NETIF_ADD_MAC_FILTER) ? ERR_OK : ERR_MEM;
}

static err_t setup_netif(struct netif *nif) {
    nif->name[0] = 'e';
    nif->name[1] = 'n';
    nif->output = etharp_output;
    nif->linkoutput = link_output;
    nif->igmp_mac_filter = group_filter;
    nif->mtu = 1500;
    nif->hwaddr_len = 6;
    memcpy(nif->hwaddr, chip.mac, 6);
    nif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET | NETIF_FLAG_IGMP;
    netif_set_hostname(nif, "iridian-node");
    return ERR_OK;
}

static void receive_frames(void) {
    static uint8_t frame[W5500_MAX_FRAME];
    for (int i = 0; i < FRAMES_PER_POLL; i++) {
        int len = w5500_receive(&chip, frame);
        if (len == 0) return;
        if (len < 0) continue;
        struct pbuf *p = pbuf_alloc(PBUF_RAW, (u16_t)len, PBUF_POOL);
        if (!p) continue;   // out of memory: drop it
        pbuf_take(p, frame, (u16_t)len);
        if (netif.input(p, &netif) != ERR_OK) pbuf_free(p);
    }
}

// --- Between lwIP and the lighting node ---

static void udp_received(void *arg, struct udp_pcb *pcb, struct pbuf *p,
                         const ip_addr_t *from, u16_t port) {
    (void)arg;
    (void)port;
    if (p->len == p->tot_len) {   // always so: a frame fits in one buffer
        uint8_t ip[4];
        memcpy(ip, ip_2_ip4(from), 4);
        if (pcb == artnet_pcb) node_artnet(node, ip, p->payload, p->len, now);
        else node_sacn(node, p->payload, p->len, now);
    }
    pbuf_free(p);
}

static struct udp_pcb *open_port(uint16_t port) {
    struct udp_pcb *pcb = udp_new();
    LWIP_ASSERT("udp", pcb != NULL);
    udp_bind(pcb, IP_ADDR_ANY, port);
    udp_recv(pcb, udp_received, NULL);
    return pcb;
}

void net_send(const uint8_t ip[4], const uint8_t *buf, size_t len) {
    struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, (u16_t)len, PBUF_RAM);
    if (!p) return;
    pbuf_take(p, buf, (u16_t)len);
    ip_addr_t to;
    IP_ADDR4(&to, ip[0], ip[1], ip[2], ip[3]);
    udp_sendto_if(artnet_pcb, p, &to, ARTNET_UDP_PORT, &netif);
    pbuf_free(p);
}

// lwIP counts the members, so two ports may share a universe.
static void group(uint16_t universe, err_t (*action)(struct netif *, const ip4_addr_t *)) {
    uint8_t ip[4];
    if (!sacn_multicast_ip(universe, ip)) return;
    ip4_addr_t address;
    IP4_ADDR(&address, ip[0], ip[1], ip[2], ip[3]);
    action(&netif, &address);
}

void net_universe(int port, uint16_t universe) {
    group(joined[port], igmp_leavegroup_netif);
    joined[port] = universe;
    group(universe, igmp_joingroup_netif);
}

// --- Starting up and watching over ---

void net_init(const struct net_hw *net_hw, struct node *n) {
    hw = net_hw;
    node = n;
    hw->reset(true);
    w5500_init(&chip, &hw->bus, n->mac);
    lwip_init();
    netif_add(&netif, NULL, NULL, NULL, NULL, setup_netif, ethernet_input);
    netif_set_default(&netif);
    netif_set_up(&netif);
    artnet_pcb = open_port(ARTNET_UDP_PORT);
    sacn_pcb = open_port(SACN_UDP_PORT);
    for (int p = 0; p < DMX_NUM_PORTS; p++) net_universe(p, n->port[p].universe);
    dhcp_start(&netif);   // waits for the link
}

static void stop_chip(uint32_t retry_ms) {
    hw->reset(true);
    netif_set_link_down(&netif);
    state = CHIP_OFF;
    next_ms = now + retry_ms;
}

static void run_chip(void) {
    bool due = (int32_t)(now - next_ms) >= 0;
    switch (state) {
    case CHIP_OFF:
        if (!due) break;
        hw->reset(false);
        state = CHIP_STARTING;
        next_ms = now + RESET_WAIT_MS;
        break;
    case CHIP_STARTING:
        if (!due) break;
        if (!w5500_start(&chip)) {
            stop_chip(RETRY_MS);
            break;
        }
        state = CHIP_RUNNING;
        next_ms = now;
        break;
    case CHIP_RUNNING:
        if (due) {
            next_ms = now + LINK_CHECK_MS;
            if (!w5500_healthy(&chip)) {
                stop_chip(RETRY_MS);
                break;
            }
            if (w5500_link(&chip)) netif_set_link_up(&netif);
            else netif_set_link_down(&netif);
        }
        receive_frames();
        break;
    }
}

// DHCP goes on trying behind a fixed address, and replaces it if a server
// turns up. That matters after a power cut, when the router starts last.
static void check_address(void) {
    if (!netif_is_link_up(&netif) || !ip4_addr_isany(netif_ip4_addr(&netif))) {
        no_address_since = now;
    } else if (now - no_address_since >= FALLBACK_MS) {
        uint8_t a[4];
        node_fallback_ip(node->mac, a);
        ip4_addr_t ip, mask, none = {0};
        IP4_ADDR(&ip, a[0], a[1], a[2], a[3]);
        IP4_ADDR(&mask, 255, 0, 0, 0);
        netif_set_addr(&netif, &ip, &mask, &none);
    }
    struct net_status s = net_status();
    node_set_address(node, s.ip, s.dhcp);
}

void net_poll(bool enabled, uint32_t now_ms) {
    now = now_ms;
    if (enabled) {
        run_chip();
    } else if (state != CHIP_OFF) {
        stop_chip(0);
    }
    sys_check_timeouts();
    check_address();
    if (state == CHIP_RUNNING) node_tick(node, now);
}

struct net_status net_status(void) {
    struct net_status s = {
        .chip = state == CHIP_RUNNING,
        .link = netif_is_link_up(&netif),
        .dhcp = dhcp_supplied_address(&netif),
        .received = chip.received, .skipped = chip.skipped,
        .sent = chip.sent, .errors = chip.errors,
    };
    memcpy(s.ip, netif_ip4_addr(&netif), 4);
    return s;
}
