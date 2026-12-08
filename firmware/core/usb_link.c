#include "usb_link.h"

#include <string.h>

#include "bytes.h"

#define MAGIC0 0x49
#define MAGIC1 0x4E
#define CRC_SIZE 2
#define MAX_FADE_MS 60000u
#define MAX_ANSWER 64

struct message {
    uint8_t type, port;
    uint16_t token, len;
    const uint8_t *payload;
};

uint16_t usb_link_crc(const uint8_t *data, size_t len) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)(data[i] << 8);
        for (int b = 0; b < 8; b++)
            crc = (uint16_t)(crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}

static uint32_t get_le32(const uint8_t *p) {
    return get_le16(p) | (uint32_t)get_le16(p + 2) << 16;
}

static void put_le32(uint8_t *p, uint32_t v) {
    put_le16(p, (uint16_t)v);
    put_le16(p + 2, (uint16_t)(v >> 16));
}

// --- Answers ---

static void answer(struct usb_link *l, const struct message *m, uint8_t type,
                   const uint8_t *payload, size_t len) {
    uint8_t b[USB_LINK_HEADER_SIZE + MAX_ANSWER + CRC_SIZE] = {MAGIC0, MAGIC1, type, m->port};
    put_le16(b + 4, m->token);
    put_le16(b + 6, (uint16_t)len);
    if (len) memcpy(b + USB_LINK_HEADER_SIZE, payload, len);
    len += USB_LINK_HEADER_SIZE;
    put_le16(b + len, usb_link_crc(b, len));
    l->io->send(b, len + CRC_SIZE);
}

static void error(struct usb_link *l, const struct message *m, enum usb_link_error code) {
    uint8_t p[2] = {(uint8_t)code, m->type};
    answer(l, m, USB_LINK_ERROR, p, sizeof p);
}

static void answer_info(struct usb_link *l, const struct message *m) {
    uint8_t p[10] = {USB_LINK_VERSION, DMX_NUM_PORTS};
    put_le16(p + 2, NODE_FIRMWARE_VERSION);
    memcpy(p + 4, l->node->mac, 6);
    answer(l, m, USB_LINK_INFO, p, sizeof p);
}

static void answer_status(struct usb_link *l, const struct message *m) {
    struct usb_link_status s;
    l->io->status(&s);
    uint8_t p[4 + 10 * DMX_NUM_PORTS] = {s.ethernet_mode, s.poe, (uint8_t)s.offer,
                                         (uint8_t)s.ports_allowed};
    for (int i = 0; i < DMX_NUM_PORTS; i++) {
        uint8_t *q = p + 4 + 10 * i;
        q[0] = (uint8_t)(s.port[i].powered | s.port[i].sending << 1);
        q[1] = (uint8_t)s.port[i].signal;
        put_le32(q + 2, s.port[i].frames);
        put_le32(q + 6, s.port[i].stalls);
    }
    _Static_assert(sizeof p <= MAX_ANSWER, "answer too long");
    answer(l, m, USB_LINK_STATUS, p, sizeof p);
}

static void answer_port(struct usb_link *l, const struct message *m, int port) {
    const struct node_port *np = &l->node->port[port];
    uint8_t p[8];
    put_le16(p, np->universe);
    p[2] = (uint8_t)np->accept;
    p[3] = (uint8_t)np->loss.mode;
    put_le32(p + 4, np->loss.fade_ms);
    answer(l, m, USB_LINK_PORT, p, sizeof p);
}

// --- Requests ---

static bool set_port(struct usb_link *l, const struct message *m, int port) {
    const uint8_t *p = m->payload;
    uint16_t universe = get_le16(p);
    uint32_t fade_ms = get_le32(p + 4);
    if (universe > ARTNET_MAX_PORT_ADDR || p[2] > NODE_ACCEPT_SACN ||
        p[3] > SIGNAL_LOSS_STOP || fade_ms > MAX_FADE_MS)
        return false;
    node_set_universe(l->node, port, universe);
    node_set_accept(l->node, port, (enum node_accept)p[2]);
    node_set_loss(l->node, port, (enum signal_loss_mode)p[3], fade_ms);
    return true;
}

static void handle(struct usb_link *l, const struct message *m, uint32_t now_ms) {
    // What each type needs: a port (or none), and a payload of some length.
    enum { NO_PORT, ONE_PORT, ANY_PORT } need;
    size_t min = 0, max = 0;
    switch (m->type) {
    case USB_LINK_HELLO:      need = NO_PORT; break;
    case USB_LINK_LEVELS:     need = ONE_PORT; max = DMX_SLOTS; break;
    case USB_LINK_END:        need = ANY_PORT; break;
    case USB_LINK_GET_STATUS: need = NO_PORT; break;
    case USB_LINK_GET_PORT:   need = ONE_PORT; break;
    case USB_LINK_SET_PORT:   need = ONE_PORT; min = max = 8; break;
    case USB_LINK_BOOT:       need = NO_PORT; min = max = 4; break;
    default: error(l, m, USB_LINK_ERR_TYPE); return;
    }
    if (m->len < min || m->len > max || m->port > DMX_NUM_PORTS ||
        (need == NO_PORT && m->port != 0) || (need == ONE_PORT && m->port == 0)) {
        error(l, m, USB_LINK_ERR_VALUE);
        return;
    }
    if ((m->type == USB_LINK_LEVELS || m->type == USB_LINK_END) && l->io->ethernet_mode()) {
        error(l, m, USB_LINK_ERR_MODE);
        return;
    }

    int port = m->port - 1;
    switch (m->type) {
    case USB_LINK_HELLO:
        answer_info(l, m);
        break;
    case USB_LINK_LEVELS:
        node_usb_levels(l->node, port, m->payload, m->len, now_ms);
        break;
    case USB_LINK_END:
        for (int p = 0; p < DMX_NUM_PORTS; p++)
            if (port < 0 || p == port) node_usb_end(l->node, p);
        break;
    case USB_LINK_GET_STATUS:
        answer_status(l, m);
        break;
    case USB_LINK_GET_PORT:
        answer_port(l, m, port);
        break;
    case USB_LINK_SET_PORT:
        if (set_port(l, m, port)) answer(l, m, USB_LINK_OK, NULL, 0);
        else error(l, m, USB_LINK_ERR_VALUE);
        break;
    case USB_LINK_BOOT:
        if (memcmp(m->payload, "BOOT", 4) == 0) l->io->boot();
        else error(l, m, USB_LINK_ERR_VALUE);
        break;
    }
}

// --- Finding messages among the bytes ---

static void drop(struct usb_link *l, size_t n) {
    l->len -= n;
    memmove(l->buf, l->buf + n, l->len);
}

// Takes one step with what is in the buffer. False when it needs more bytes.
static bool step(struct usb_link *l, uint32_t now_ms) {
    const uint8_t *b = l->buf;
    bool bad = (l->len > 0 && b[0] != MAGIC0) || (l->len > 1 && b[1] != MAGIC1);
    if (!bad) {
        if (l->len < USB_LINK_HEADER_SIZE) return false;
        uint16_t len = get_le16(b + 6);
        size_t total = USB_LINK_HEADER_SIZE + (size_t)len + CRC_SIZE;
        bad = len > USB_LINK_MAX_PAYLOAD;
        if (!bad && l->len < total) return false;
        if (!bad && usb_link_crc(b, total - CRC_SIZE) == get_le16(b + total - CRC_SIZE)) {
            struct message m = {b[2], b[3], get_le16(b + 4), len, b + USB_LINK_HEADER_SIZE};
            handle(l, &m, now_ms);
            drop(l, total);
            return true;
        }
    }
    // Not a message: look for the next place where one could start.
    size_t skip = 1;
    while (skip < l->len && b[skip] != MAGIC0) skip++;
    l->bad_bytes += (uint32_t)skip;
    drop(l, skip);
    return true;
}

void usb_link_init(struct usb_link *l, const struct usb_link_io *io, struct node *node) {
    *l = (struct usb_link){.io = io, .node = node};
}

void usb_link_reset(struct usb_link *l) { l->len = 0; }

void usb_link_receive(struct usb_link *l, const uint8_t *data, size_t len, uint32_t now_ms) {
    if (len == 0) return;
    if (now_ms - l->last_ms >= USB_LINK_STALE_MS) l->len = 0;
    l->last_ms = now_ms;
    while (len > 0) {
        size_t n = sizeof l->buf - l->len;   // never 0: a full buffer is a message
        if (n > len) n = len;
        memcpy(l->buf + l->len, data, n);
        l->len += n;
        data += n;
        len -= n;
        while (l->len > 0 && step(l, now_ms)) {}
    }
}
