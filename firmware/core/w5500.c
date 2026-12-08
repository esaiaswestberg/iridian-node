#include "w5500.h"

#include <string.h>

#include "bytes.h"

// Control byte: block in bits 7-3, write in bit 2.
#define BLOCK(n) ((uint8_t)((n) << 3))
#define WRITE    0x04
#define COMMON   BLOCK(0)
#define SOCKET   BLOCK(1)          // socket 0, the only one that can do MACRAW
#define SOCKET_N(n) BLOCK(4 * (n) + 1)
#define TX       BLOCK(2)
#define RX       BLOCK(3)

// Common registers
#define SHAR     0x0009            // MAC address
#define PHYCFGR  0x002E
#define VERSIONR 0x0039

// Socket registers
#define SN_MR    0x00
#define SN_CR    0x01
#define SN_IR    0x02
#define SN_SR    0x03
#define SN_RXBUF 0x1E
#define SN_TXBUF 0x1F
#define SN_TX_FSR 0x20             // free space
#define SN_TX_WR 0x24
#define SN_RX_RSR 0x26             // received size
#define SN_RX_RD 0x28

// Receives everything: our own filter picks what we want. The chip's filter is
// not documented clearly enough about multicast, which sACN needs. IPv6 frames
// are blocked.
#define MR_MACRAW    (0x04 | 0x10)
#define SR_MACRAW    0x42
#define CR_OPEN      0x01
#define CR_CLOSE     0x10
#define CR_SEND      0x20
#define CR_RECV      0x40
#define IR_SENT      0x10

#define VERSION      4
#define BUFFER_KB    16            // all of the chip's memory for socket 0
#define TRIES        2000          // a few milliseconds of register reads

static uint8_t get8(struct w5500 *w, uint16_t addr, uint8_t block) {
    uint8_t v;
    w->bus->read(addr, block, &v, 1);
    return v;
}

static uint16_t get16(struct w5500 *w, uint16_t addr) {
    uint8_t v[2];
    w->bus->read(addr, SOCKET, v, 2);
    return get_be16(v);
}

static void set8(struct w5500 *w, uint16_t addr, uint8_t block, uint8_t v) {
    w->bus->write(addr, block | WRITE, &v, 1);
}

static void set16(struct w5500 *w, uint16_t addr, uint16_t v) {
    uint8_t b[2];
    put_be16(b, v);
    w->bus->write(addr, SOCKET | WRITE, b, 2);
}

// The register clears itself once the chip has taken the command.
static bool command(struct w5500 *w, uint8_t cmd) {
    set8(w, SN_CR, SOCKET, cmd);
    for (int i = 0; i < TRIES; i++)
        if (get8(w, SN_CR, SOCKET) == 0) return true;
    return false;
}

// These change while they are read, so read until two values agree.
static uint16_t get16_stable(struct w5500 *w, uint16_t addr) {
    uint16_t a = get16(w, addr);
    for (int i = 0; i < 10; i++) {
        uint16_t b = get16(w, addr);
        if (a == b) break;
        a = b;
    }
    return a;
}

static bool open_socket(struct w5500 *w) {
    set8(w, SN_MR, SOCKET, MR_MACRAW);
    return command(w, CR_OPEN) && get8(w, SN_SR, SOCKET) == SR_MACRAW;
}

void w5500_init(struct w5500 *w, const struct w5500_bus *bus, const uint8_t mac[6]) {
    *w = (struct w5500){.bus = bus};
    memcpy(w->mac, mac, 6);
}

bool w5500_start(struct w5500 *w) {
    if (get8(w, VERSIONR, COMMON) != VERSION) return false;
    w->bus->write(SHAR, COMMON | WRITE, w->mac, 6);
    for (int n = 7; n >= 0; n--) {
        uint8_t kb = n == 0 ? BUFFER_KB : 0;
        set8(w, SN_RXBUF, SOCKET_N(n), kb);
        set8(w, SN_TXBUF, SOCKET_N(n), kb);
    }
    return open_socket(w);
}

bool w5500_healthy(struct w5500 *w) {
    return get8(w, VERSIONR, COMMON) == VERSION && get8(w, SN_SR, SOCKET) == SR_MACRAW;
}

bool w5500_link(struct w5500 *w) { return get8(w, PHYCFGR, COMMON) & 1; }

bool w5500_group(struct w5500 *w, const uint8_t mac[6], bool add) {
    for (int i = 0; i < w->groups; i++) {
        if (memcmp(w->group[i], mac, 6) != 0) continue;
        if (!add) memmove(w->group[i], w->group[--w->groups], 6);
        return true;
    }
    if (!add) return true;
    if (w->groups == W5500_MAX_GROUPS) return false;
    memcpy(w->group[w->groups++], mac, 6);
    return true;
}

static bool wanted(const struct w5500 *w, const uint8_t *to) {
    static const uint8_t broadcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    if (memcmp(to, w->mac, 6) == 0 || memcmp(to, broadcast, 6) == 0) return true;
    for (int i = 0; i < w->groups; i++)
        if (memcmp(to, w->group[i], 6) == 0) return true;
    return false;
}

int w5500_receive(struct w5500 *w, uint8_t *buf) {
    uint16_t size = get16_stable(w, SN_RX_RSR);
    if (size == 0) return 0;

    // Two bytes of length (counting themselves), then the frame. First read
    // only who it is for: a busy network carries many frames that are not.
    uint16_t at = get16(w, SN_RX_RD);
    uint8_t head[8];
    w->bus->read(at, RX, head, sizeof head);
    uint16_t total = get_be16(head);
    if (total < 2 + 14 || total > 2 + W5500_MAX_FRAME || total > size) {
        // We have lost our place in the buffer: start afresh.
        w->errors++;
        command(w, CR_CLOSE);
        open_socket(w);
        return 0;
    }
    int len = -1;
    if (wanted(w, head + 2)) {
        len = total - 2;
        w->bus->read((uint16_t)(at + 2), RX, buf, (size_t)len);
        w->received++;
    } else {
        w->skipped++;
    }
    set16(w, SN_RX_RD, (uint16_t)(at + total));
    if (!command(w, CR_RECV)) w->errors++;
    return len;
}

bool w5500_send(struct w5500 *w, const uint8_t *frame, size_t len) {
    static const uint8_t padding[60];
    size_t padded = len < sizeof padding ? sizeof padding : len;
    if (len > W5500_MAX_FRAME || get16_stable(w, SN_TX_FSR) < padded) {
        w->errors++;
        return false;
    }
    uint16_t at = get16(w, SN_TX_WR);
    w->bus->write(at, TX | WRITE, frame, len);
    if (padded > len)   // Ethernet's shortest frame
        w->bus->write((uint16_t)(at + len), TX | WRITE, padding, padded - len);
    set16(w, SN_TX_WR, (uint16_t)(at + padded));
    set8(w, SN_IR, SOCKET, IR_SENT);
    command(w, CR_SEND);
    for (int i = 0; i < TRIES; i++) {
        if (get8(w, SN_IR, SOCKET) & IR_SENT) {
            w->sent++;
            return true;
        }
    }
    w->errors++;
    return false;
}
