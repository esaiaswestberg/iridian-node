#include "node.h"

#include <stdio.h>
#include <string.h>

static const uint8_t NO_IP[4];

static uint16_t default_universe(int port) { return (uint16_t)(port + 1); }

void node_init(struct node *n, const struct node_io *io, const uint8_t mac[6]) {
    *n = (struct node){.io = io};
    memcpy(n->mac, mac, 6);
    snprintf(n->long_name, sizeof n->long_name, "Iridian Node %02X%02X%02X",
             mac[3], mac[4], mac[5]);
    for (int p = 0; p < DMX_NUM_PORTS; p++) {
        n->port[p].universe = default_universe(p);
        n->port[p].loss = SIGNAL_LOSS_CONFIG_DEFAULT;
        snprintf(n->port[p].name, sizeof n->port[p].name, "Iridian DMX %d", p + 1);
    }
}

void node_set_address(struct node *n, const uint8_t ip[4], bool dhcp) {
    memcpy(n->ip, ip, 4);
    n->dhcp = dhcp;
}

void node_fallback_ip(const uint8_t mac[6], uint8_t ip[4]) {
    ip[0] = 2;
    ip[1] = (uint8_t)(mac[3] + (NODE_OEM >> 8) + (NODE_OEM & 0xFF));
    ip[2] = mac[4];
    ip[3] = mac[5];
}

// --- Which sender to listen to ---

static uint32_t timeout_ms(const struct node_port *p, enum node_source_kind kind) {
    switch (kind) {
    case NODE_SOURCE_SACN: return SACN_LOSS_TIMEOUT_MS;
    case NODE_SOURCE_USB:  return NODE_USB_TIMEOUT_MS;
    default:               return p->loss.timeout_ms;
    }
}

static void send_loss(struct node *n, int port) {
    struct node_port *p = &n->port[port];
    struct signal_loss_config c = p->loss;
    c.timeout_ms = timeout_ms(p, p->source.kind);
    n->io->set_loss(port, c);
}

void node_set_loss(struct node *n, int port, enum signal_loss_mode mode, uint32_t fade_ms) {
    n->port[port].loss.mode = mode;
    n->port[port].loss.fade_ms = fade_ms;
    send_loss(n, port);
}

void node_set_universe(struct node *n, int port, uint16_t universe) {
    struct node_port *p = &n->port[port];
    if (p->universe == universe) return;
    p->universe = universe;
    if (p->source.kind != NODE_SOURCE_USB) p->source.kind = NODE_SOURCE_NONE;
    n->io->universe(port, universe);
}

void node_set_accept(struct node *n, int port, enum node_accept accept) {
    struct node_port *p = &n->port[port];
    if (p->accept == accept) return;
    p->accept = accept;
    if (p->source.kind != NODE_SOURCE_USB) p->source.kind = NODE_SOURCE_NONE;
}

static bool listening(const struct node_port *p, uint32_t now_ms) {
    return p->source.kind != NODE_SOURCE_NONE &&
           now_ms - p->source.last_ms < timeout_ms(p, p->source.kind);
}

static bool is_current(const struct node_port *p, const struct node_source *s,
                       uint32_t now_ms) {
    return listening(p, now_ms) && p->source.kind == s->kind &&
           memcmp(p->source.id, s->id, sizeof s->id) == 0;
}

static bool outranks(const struct node_source *a, const struct node_source *b) {
    if (a->priority != b->priority) return a->priority > b->priority;
    if (a->kind != b->kind) return a->kind == NODE_SOURCE_SACN;
    return memcmp(a->id, b->id, sizeof a->id) < 0;
}

// Levels from s: passes them on if s is the sender to listen to.
static void take(struct node *n, int port, const struct node_source *s,
                 const uint8_t *slots, size_t len) {
    struct node_port *p = &n->port[port];
    if (!is_current(p, s, s->last_ms) && listening(p, s->last_ms) &&
        !outranks(s, &p->source))
        return;
    bool new_kind = p->source.kind != s->kind;
    p->source = *s;
    if (new_kind) send_loss(n, port);
    n->io->levels(port, slots, len, s->last_ms);
}

// --- USB ---

void node_usb_levels(struct node *n, int port, const uint8_t *slots, size_t len,
                     uint32_t now_ms) {
    struct node_source s = {.kind = NODE_SOURCE_USB, .priority = NODE_USB_PRIORITY,
                            .last_ms = now_ms};
    take(n, port, &s, slots, len);
}

void node_usb_end(struct node *n, int port) {
    if (n->port[port].source.kind != NODE_SOURCE_USB) return;
    n->port[port].source.kind = NODE_SOURCE_NONE;
    n->io->terminated(port);
}

// --- sACN ---

void node_sacn(struct node *n, const uint8_t *buf, size_t len, uint32_t now_ms) {
    struct sacn_data d;
    if (sacn_parse_data(buf, len, &d) != SACN_OK || d.preview) return;

    struct node_source s = {.kind = NODE_SOURCE_SACN, .priority = d.priority,
                            .sequence = d.sequence, .last_ms = now_ms};
    memcpy(s.id, d.cid, sizeof s.id);

    for (int i = 0; i < DMX_NUM_PORTS; i++) {
        struct node_port *p = &n->port[i];
        if (p->universe != d.universe || p->accept == NODE_ACCEPT_ARTNET) continue;
        bool current = is_current(p, &s, now_ms);
        if (current && !sacn_sequence_ok(p->source.sequence, d.sequence)) continue;
        if (d.terminated) {
            if (!current) continue;
            p->source.kind = NODE_SOURCE_NONE;
            n->io->terminated(i);
        } else if (d.start_code != DMX_START_CODE_NULL) {
            if (current) p->source.sequence = d.sequence;
        } else {
            take(n, i, &s, d.slots, d.slot_count);
        }
    }
}

// --- Art-Net ---

static void artnet_dmx(struct node *n, const uint8_t from[4], const struct artnet_dmx *d,
                       uint32_t now_ms) {
    struct node_source s = {.kind = NODE_SOURCE_ARTNET, .priority = NODE_ARTNET_PRIORITY,
                            .sequence = d->sequence, .last_ms = now_ms};
    memcpy(s.id, from, 4);
    for (int i = 0; i < DMX_NUM_PORTS; i++) {
        struct node_port *p = &n->port[i];
        if (p->universe != d->port_address || p->accept == NODE_ACCEPT_SACN) continue;
        if (is_current(p, &s, now_ms) && !artnet_sequence_ok(p->source.sequence, d->sequence))
            continue;
        take(n, i, &s, d->data, d->length);
    }
}

static void send_reply(struct node *n, const uint8_t to[4], int port, uint32_t now_ms) {
    const struct node_port *p = &n->port[port];
    struct artnet_poll_reply r = {
        .firmware = NODE_FIRMWARE_VERSION,
        .oem = NODE_OEM,
        .esta = NODE_ESTA,
        .status1 = ARTNET_STATUS1_INDICATORS_NORMAL | ARTNET_STATUS1_NET_PROGRAMMED,
        .style = ARTNET_STYLE_NODE,
        .status2 = ARTNET_STATUS2_SACN | ARTNET_STATUS2_15BIT | ARTNET_STATUS2_DHCP_CAPABLE,
        .status3 = ARTNET_STATUS3_FAIL_PROGRAMMABLE,
        .refresh_rate = 44,
    };
    if (n->dhcp) r.status2 |= ARTNET_STATUS2_DHCP_USED;
    if (p->loss.mode == SIGNAL_LOSS_FADE) r.status3 |= ARTNET_STATUS3_FAIL_ZERO;
    memcpy(r.ip, n->ip, 4);
    memcpy(r.bind_ip, n->ip, 4);
    memcpy(r.mac, n->mac, 6);
    memcpy(r.port_name, p->name, sizeof r.port_name);
    memcpy(r.long_name, n->long_name, sizeof r.long_name);
    artnet_poll_reply_set_output(&r, p->universe, (uint8_t)(port + 1));
    if (listening(p, now_ms)) r.good_output_a[0] |= ARTNET_GOOD_OUTPUT_A_ACTIVE;
    if (p->accept == NODE_ACCEPT_SACN) r.good_output_a[0] |= ARTNET_GOOD_OUTPUT_A_SACN;
    r.good_output_b[0] = ARTNET_GOOD_OUTPUT_B_RDM_OFF | ARTNET_GOOD_OUTPUT_B_CONTINUOUS |
                         ARTNET_GOOD_OUTPUT_B_NO_DISCOVERY | ARTNET_GOOD_OUTPUT_B_NO_BACKGROUND;
    artnet_poll_reply_set_report(&r, 1, n->replies_sent++, "OK");

    uint8_t buf[ARTNET_POLL_REPLY_SIZE];
    size_t len = artnet_build_poll_reply(&r, buf, sizeof buf);
    n->io->send(to, buf, len);
}

// Notes that a controller wants an answer. Art-Net asks for a random wait of up
// to a second, so that a big rig does not answer all at once.
static void artnet_poll(struct node *n, const uint8_t from[4], const struct artnet_poll *poll,
                        uint32_t now_ms) {
    uint8_t ports = 0;
    for (int i = 0; i < DMX_NUM_PORTS; i++)
        if (artnet_poll_wants(poll, n->port[i].universe)) ports |= (uint8_t)(1u << i);
    if (!ports) return;

    int slot = -1;
    for (int i = 0; i < NODE_MAX_REPLIES; i++) {
        if (n->reply[i].ports && memcmp(n->reply[i].ip, from, 4) == 0) {
            n->reply[i].ports |= ports;   // already waiting
            return;
        }
        if (!n->reply[i].ports && slot < 0) slot = i;
    }
    if (slot < 0) return;   // too many at once; they ask again in 3 s
    memcpy(n->reply[slot].ip, from, 4);
    n->reply[slot].ports = ports;
    n->reply[slot].due_ms = now_ms + n->io->random() % 1000;
}

static void artnet_address(struct node *n, const uint8_t from[4],
                           const struct artnet_address *a, uint32_t now_ms) {
    int port = a->bind_index ? a->bind_index - 1 : 0;
    if (port >= DMX_NUM_PORTS) return;
    struct node_port *p = &n->port[port];

    if (a->port_name[0]) memcpy(p->name, a->port_name, sizeof p->name);
    if (a->long_name[0]) memcpy(n->long_name, a->long_name, sizeof n->long_name);

    node_set_universe(n, port, artnet_address_apply(a, p->universe, default_universe(port)));

    static const uint8_t dark[DMX_SLOTS];
    switch (a->command) {
    case ARTNET_AC_FAIL_HOLD:
        node_set_loss(n, port, SIGNAL_LOSS_HOLD, p->loss.fade_ms);
        break;
    case ARTNET_AC_FAIL_ZERO:
        node_set_loss(n, port, SIGNAL_LOSS_FADE, 0);
        break;
    case ARTNET_AC_ARTNET_SEL0:
    case ARTNET_AC_ACN_SEL0:
        node_set_accept(n, port, a->command == ARTNET_AC_ACN_SEL0 ? NODE_ACCEPT_SACN
                                                                  : NODE_ACCEPT_ARTNET);
        break;
    case ARTNET_AC_CLEAR_OP0:
        n->io->levels(port, dark, sizeof dark, now_ms);
        break;
    }
    send_reply(n, from, port, now_ms);
}

void node_artnet(struct node *n, const uint8_t from[4], const uint8_t *buf, size_t len,
                 uint32_t now_ms) {
    uint16_t opcode;
    if (artnet_get_opcode(buf, len, &opcode) != ARTNET_OK) return;
    union {
        struct artnet_dmx dmx;
        struct artnet_poll poll;
        struct artnet_address address;
    } u;
    switch (opcode) {
    case ARTNET_OP_DMX:
        if (artnet_parse_dmx(buf, len, &u.dmx) == ARTNET_OK)
            artnet_dmx(n, from, &u.dmx, now_ms);
        break;
    case ARTNET_OP_POLL:
        if (artnet_parse_poll(buf, len, &u.poll) == ARTNET_OK)
            artnet_poll(n, from, &u.poll, now_ms);
        break;
    case ARTNET_OP_ADDRESS:
        if (artnet_parse_address(buf, len, &u.address) == ARTNET_OK)
            artnet_address(n, from, &u.address, now_ms);
        break;
    }
}

void node_tick(struct node *n, uint32_t now_ms) {
    if (memcmp(n->ip, NO_IP, 4) == 0) return;
    for (int i = 0; i < NODE_MAX_REPLIES; i++) {
        uint8_t ports = n->reply[i].ports;
        if (!ports || (int32_t)(now_ms - n->reply[i].due_ms) < 0) continue;
        n->reply[i].ports = 0;
        for (int p = 0; p < DMX_NUM_PORTS; p++)
            if (ports & (1u << p)) send_reply(n, n->reply[i].ip, p, now_ms);
    }
}
