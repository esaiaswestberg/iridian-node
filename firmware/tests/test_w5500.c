#include "w5500_sim.h"

static const uint8_t MAC[6] = {0x00, 0x04, 0xA3, 1, 2, 3};
static const uint8_t GROUP[6] = {0x01, 0x00, 0x5E, 0x7F, 0, 1};
static struct w5500 w;
static uint8_t frame[1600], buf[W5500_MAX_FRAME];

static void begin(uint16_t first_pointer) {
    memset(&sim, 0, sizeof sim);
    sim.link = true;
    sim.first_pointer = first_pointer;
    sim_reset(false);
    w5500_init(&w, &sim_bus, MAC);
    CHECK(w5500_start(&w));
}

static void make(const uint8_t *to, size_t len) {
    for (size_t i = 0; i < len; i++) frame[i] = (uint8_t)test_random();
    memcpy(frame, to, 6);
}

static void start(void) {
    begin(0);
    CHECK(memcmp(sim.common + 9, MAC, 6) == 0);
    for (int n = 1; n < 8; n++) CHECK_EQ(sim.sreg[n][0x1E], 0);
    CHECK(w5500_healthy(&w));
    CHECK(w5500_link(&w));
    sim.link = false;
    CHECK(!w5500_link(&w));
    sim_reset(false);   // the chip forgets everything
    CHECK(!w5500_healthy(&w));
    sim.missing = true;
    CHECK(!w5500_start(&w));
}

// Every length, and many times round the buffer and past the 16-bit wrap.
static void receive_every_length(void) {
    begin(0xFF00);
    CHECK_EQ(w5500_receive(&w, buf), 0);
    for (size_t len = 14; len <= W5500_MAX_FRAME; len++) {
        make(MAC, len);
        sim_arrive(frame, len);
        CHECK_EQ(w5500_receive(&w, buf), len);
        CHECK(memcmp(buf, frame, len) == 0);
        CHECK_EQ(w5500_receive(&w, buf), 0);
    }
    CHECK_EQ(w.errors, 0);
}

static void several_waiting(void) {
    begin(16000);
    for (int round = 0; round < 50; round++) {
        uint32_t seed = test_seed;
        for (int i = 0; i < 20; i++) { make(MAC, 60 + (size_t)i * 30); CHECK(sim_arrive(frame, 60 + (size_t)i * 30)); }
        test_seed = seed;
        for (int i = 0; i < 20; i++) {
            make(MAC, 60 + (size_t)i * 30);
            CHECK_EQ(w5500_receive(&w, buf), 60 + i * 30);
            CHECK(memcmp(buf, frame, 60 + (size_t)i * 30) == 0);
        }
    }
}

static void only_frames_for_us(void) {
    begin(0);
    const uint8_t other[6] = {0, 4, 0xA3, 9, 9, 9}, all[6] = {255, 255, 255, 255, 255, 255};
    make(other, 600); sim_arrive(frame, 600);
    sim.rx_bytes = 0;
    CHECK_EQ(w5500_receive(&w, buf), -1);
    CHECK(sim.rx_bytes < 20);   // skipped without reading it
    make(all, 60); sim_arrive(frame, 60); CHECK_EQ(w5500_receive(&w, buf), 60);
    make(GROUP, 60); sim_arrive(frame, 60); CHECK_EQ(w5500_receive(&w, buf), -1);
    CHECK(w5500_group(&w, GROUP, true));
    sim_arrive(frame, 60); CHECK_EQ(w5500_receive(&w, buf), 60);
    CHECK(w5500_group(&w, GROUP, false));
    sim_arrive(frame, 60); CHECK_EQ(w5500_receive(&w, buf), -1);
    CHECK_EQ(w.skipped, 3);
}

static void groups(void) {
    begin(0);
    uint8_t g[6];
    memcpy(g, GROUP, 6);
    for (int i = 0; i < W5500_MAX_GROUPS; i++) { g[5] = (uint8_t)i; CHECK(w5500_group(&w, g, true)); CHECK(w5500_group(&w, g, true)); }
    g[5] = 99; CHECK(!w5500_group(&w, g, true));
    for (int i = 0; i < W5500_MAX_GROUPS; i += 2) { g[5] = (uint8_t)i; CHECK(w5500_group(&w, g, false)); }
    for (int i = 0; i < W5500_MAX_GROUPS; i++) {
        g[5] = (uint8_t)i;
        make(g, 60); sim_arrive(frame, 60);
        CHECK_EQ(w5500_receive(&w, buf), i % 2 ? 60 : -1);
    }
}

static void recovers_from_a_bad_length(void) {
    static const uint16_t bad[] = {0, 1, 15, 1517, 0xFFFF, 1000};   // 1000: more than arrived
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        begin(100);
        make(MAC, 100); sim_arrive(frame, 100);
        sim_put16(sim.rx + 100, bad[i]);
        CHECK_EQ(w5500_receive(&w, buf), 0);
        CHECK_EQ(w.errors, 1);
        sim_arrive(frame, 100);
        CHECK_EQ(w5500_receive(&w, buf), 100);
    }
}

static void send(void) {
    begin(0xFF00);
    for (size_t len = 14; len <= W5500_MAX_FRAME; len++) {
        make(GROUP, len);
        sim.sent_count = 0;
        CHECK(w5500_send(&w, frame, len));
        CHECK_EQ(sim.sent_count, 1);
        CHECK_EQ(sim.sent[0].len, len < 60 ? 60 : len);
        CHECK(memcmp(sim.sent[0].data, frame, len) == 0);
        for (size_t i = len; i < 60; i++) CHECK_EQ(sim.sent[0].data[i], 0);
    }
    CHECK(!w5500_send(&w, frame, W5500_MAX_FRAME + 1));
    sim.jam = true;
    CHECK(!w5500_send(&w, frame, 100));   // gives up
    sim.jam = false;
    CHECK(w5500_send(&w, frame, 100));
}

int main(void) {
    RUN(start);
    RUN(receive_every_length);
    RUN(several_waiting);
    RUN(only_frames_for_us);
    RUN(groups);
    RUN(recovers_from_a_bad_length);
    RUN(send);
    return TEST_RESULT();
}
