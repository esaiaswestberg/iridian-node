// A simulated W5500: the parts of it that core/w5500.c uses.
#ifndef W5500_SIM_H
#define W5500_SIM_H

#include "test.h"
#include "w5500.h"

#define SIM_BUF 16384
#define SIM_FRAMES 64

static struct {
    bool reset, missing, link, jam;       // jam: frames never go out
    uint8_t common[0x40], sreg[8][0x30];
    uint8_t rx[SIM_BUF], tx[SIM_BUF];
    uint16_t rx_rd, rx_wr, tx_rd;
    uint16_t first_pointer;               // where the buffer pointers start
    struct { uint8_t data[1600]; size_t len; } sent[SIM_FRAMES];
    int sent_count, overflows, transfers;
    size_t rx_bytes;                      // read from the receive buffer
} sim;

static void sim_reset(bool held) {
    sim.reset = held;
    memset(sim.common, 0, sizeof sim.common);
    memset(sim.sreg, 0, sizeof sim.sreg);
    memset(sim.sreg[0] + 0x1E, 2, 2);
    sim.common[0x39] = 4;
}

static uint16_t sim_get16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void sim_put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

static bool sim_open(void) {
    return !sim.reset && !sim.missing && sim.sreg[0][3] == 0x42;
}

static void sim_read(uint16_t addr, uint8_t control, uint8_t *buf, size_t len) {
    int block = control >> 3;
    sim.transfers++;
    CHECK_EQ(control & 7, 0);
    if (sim.reset || sim.missing) { memset(buf, 0, len); return; }
    sim.common[0x2E] = sim.link ? 0xBF : 0xB8;
    uint8_t *s = sim.sreg[0];
    sim_put16(s + 0x20, SIM_BUF);
    sim_put16(s + 0x26, (uint16_t)(sim.rx_wr - sim.rx_rd));
    for (size_t i = 0; i < len; i++) {
        uint16_t a = (uint16_t)(addr + i);
        if (block == 0) { CHECK(a < 0x40); buf[i] = sim.common[a & 0x3F]; }
        else if (block == 1) { CHECK(a < 0x30); buf[i] = s[a % 0x30]; }
        else if (block == 3) { buf[i] = sim.rx[a % SIM_BUF]; sim.rx_bytes++; }
        else CHECK(!"read of an unexpected block");
    }
}

static void sim_command(uint8_t cmd) {
    uint8_t *s = sim.sreg[0];
    if (cmd == 0x01 && (s[0] & 0x0F) == 4) {
        CHECK_EQ(s[0x1E], 16);   // all the memory
        CHECK_EQ(s[0x1F], 16);
        s[3] = 0x42;
        sim.rx_rd = sim.rx_wr = sim.tx_rd = sim.first_pointer;
        sim_put16(s + 0x28, sim.rx_rd);
        sim_put16(s + 0x24, sim.tx_rd);
    } else if (cmd == 0x10) {
        s[3] = 0;
    } else if (cmd == 0x20) {
        CHECK_EQ(s[3], 0x42);
        uint16_t end = sim_get16(s + 0x24);
        size_t len = (uint16_t)(end - sim.tx_rd);
        CHECK(len >= 60 && len <= 1514);
        if (sim.sent_count < SIM_FRAMES && len <= 1514) {
            for (size_t i = 0; i < len; i++)
                sim.sent[sim.sent_count].data[i] = sim.tx[(sim.tx_rd + i) % SIM_BUF];
            sim.sent[sim.sent_count++].len = len;
        }
        sim.tx_rd = end;
        if (!sim.jam) s[2] |= 0x10;
    } else if (cmd == 0x40) {
        sim.rx_rd = sim_get16(s + 0x28);
    } else {
        CHECK(!"unexpected command");
    }
}

static void sim_write(uint16_t addr, uint8_t control, const uint8_t *buf, size_t len) {
    int block = control >> 3;
    sim.transfers++;
    CHECK_EQ(control & 7, 4);
    if (sim.reset || sim.missing) return;
    for (size_t i = 0; i < len; i++) {
        uint16_t a = (uint16_t)(addr + i);
        if (block == 0) { CHECK(a < 0x40); sim.common[a & 0x3F] = buf[i]; }
        else if (block == 2) sim.tx[a % SIM_BUF] = buf[i];
        else if (block % 4 == 1) {
            CHECK(a < 0x30);
            if (block == 1 && a == 1) sim_command(buf[i]);
            else if (block == 1 && a == 2) sim.sreg[0][2] &= (uint8_t)~buf[i];
            else sim.sreg[block / 4][a % 0x30] = buf[i];
        } else CHECK(!"write to an unexpected block");
    }
}

// A frame arrives from the network.
static bool sim_arrive(const uint8_t *frame, size_t len) {
    if (!sim_open() || !sim.link) return false;
    if (len + 2 > SIM_BUF - (size_t)(uint16_t)(sim.rx_wr - sim.rx_rd)) { sim.overflows++; return false; }
    uint8_t head[2];
    sim_put16(head, (uint16_t)(len + 2));
    for (size_t i = 0; i < len + 2; i++)
        sim.rx[sim.rx_wr++ % SIM_BUF] = i < 2 ? head[i] : frame[i - 2];
    return true;
}

static const struct w5500_bus sim_bus = {sim_read, sim_write};

#endif
