// The whole Ethernet path: app/net.c with the real lwIP library, on a simulated
// W5500, with a pretend DHCP server and lighting desk at the other end of the
// cable. One long story: net.c can be started only once.
#include "net.h"
#include "w5500_sim.h"

static const uint8_t MAC[6] = {0x00, 0x04, 0xA3, 0x12, 0x34, 0x56};
static const uint8_t DESK_MAC[6] = {0x02, 0, 0, 0, 0, 0x64};
static const uint8_t ALL[6] = {255, 255, 255, 255, 255, 255};
static const uint8_t DESK[4] = {10, 0, 0, 100}, LEASE[4] = {10, 0, 0, 77};
static const uint8_t FIXED[4] = {2, 0x11, 0x34, 0x56};

static struct node node;
static uint32_t now = 1000;
static bool enabled, dhcp_server;
static int levels_count[DMX_NUM_PORTS], replies, discovers;
static uint8_t level[DMX_NUM_PORTS];
static struct artnet_poll_reply reply[16];
static uint32_t joins, leaves;   // one bit per universe

static void io_levels(int p, const uint8_t *s, size_t len, uint32_t at) {
    (void)len; (void)at;
    levels_count[p]++;
    level[p] = s[0];
}
static void io_terminated(int p) { (void)p; }
static void io_set_loss(int p, struct signal_loss_config c) { (void)p; (void)c; }
static uint32_t io_random(void) { return 100; }
static const struct node_io io = {net_send, io_levels, io_terminated, io_set_loss,
                                  net_universe, io_random};
static const struct net_hw hw = {{sim_read, sim_write}, sim_reset};

// --- The other end of the cable ---

static uint16_t checksum(const uint8_t *p, size_t len) {
    uint32_t sum = 0;
    for (size_t i = 0; i < len; i += 2) sum += (uint32_t)(p[i] << 8 | p[i + 1]);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)~sum;
}

static void arrive_ip(const uint8_t to_mac[6], const uint8_t to[4], uint8_t protocol,
                      const uint8_t *body, size_t len) {
    static uint8_t f[1514];
    memset(f, 0, sizeof f);
    memcpy(f, to_mac, 6); memcpy(f + 6, DESK_MAC, 6); f[12] = 8;
    uint8_t *ip = f + 14;
    ip[0] = 0x45; sim_put16(ip + 2, (uint16_t)(20 + len)); ip[8] = 4; ip[9] = protocol;
    memcpy(ip + 12, DESK, 4); memcpy(ip + 16, to, 4);
    sim_put16(ip + 10, checksum(ip, 20));
    memcpy(ip + 20, body, len);
    size_t total = 34 + len;
    sim_arrive(f, total < 60 ? 60 : total);
}

static void arrive_udp(const uint8_t to_mac[6], const uint8_t to[4], uint16_t from_port,
                       uint16_t port, const uint8_t *data, size_t len) {
    static uint8_t b[1480];
    sim_put16(b, from_port); sim_put16(b + 2, port);
    sim_put16(b + 4, (uint16_t)(8 + len)); sim_put16(b + 6, 0);
    memcpy(b + 8, data, len);
    arrive_ip(to_mac, to, 17, b, 8 + len);
}

static void dhcp_answer(const uint8_t *q) {
    uint8_t type = 0, a[300] = {0};
    for (const uint8_t *o = q + 240; *o != 255; o += 2 + o[1]) if (*o == 53) type = o[2];
    if (type == 1) discovers++;
    if (!dhcp_server || (type != 1 && type != 3)) return;
    a[0] = 2; a[1] = 1; a[2] = 6;
    memcpy(a + 4, q + 4, 4);
    memcpy(a + 16, LEASE, 4);
    memcpy(a + 28, MAC, 6);
    const uint8_t options[] = {0x63, 0x82, 0x53, 0x63, 53, 1, type == 1 ? 2 : 5, 54, 4, 10, 0, 0, 100,
                               51, 4, 0, 0, 14, 16, 1, 4, 255, 0, 0, 0, 255};
    memcpy(a + 236, options, sizeof options);
    arrive_udp(ALL, ALL, 67, 68, a, sizeof a);
}

static void igmp_seen(uint8_t type, const uint8_t *g) {
    if (g[0] != 239 || g[2] != 0 || g[3] > 31) return;
    if (type == 0x16) joins |= 1u << g[3];
    if (type == 0x17) leaves |= 1u << g[3];
}

static void node_sent(const uint8_t *f) {
    CHECK(memcmp(f + 6, MAC, 6) == 0);
    if (f[12] == 8 && f[13] == 6) {   // ARP question: the desk answers
        if (f[21] != 1 || memcmp(f + 38, DESK, 4) != 0) return;
        uint8_t a[60] = {0};
        memcpy(a, MAC, 6); memcpy(a + 6, DESK_MAC, 6); memcpy(a + 12, f + 12, 9); a[21] = 2;
        memcpy(a + 22, DESK_MAC, 6); memcpy(a + 28, DESK, 4); memcpy(a + 32, f + 22, 10);
        sim_arrive(a, sizeof a);
        return;
    }
    if (f[12] != 8 || f[13] != 0) return;
    const uint8_t *ip = f + 14, *body = ip + (ip[0] & 15) * 4;
    CHECK_EQ(checksum(ip, (size_t)(ip[0] & 15) * 4), 0);
    if (ip[9] == 2) igmp_seen(body[0], body + 4);
    if (ip[9] != 17) return;
    uint16_t port = sim_get16(body + 2), len = sim_get16(body + 4);
    if (port == 67) dhcp_answer(body + 8);
    if (port == 6454) {
        CHECK_EQ(sim_get16(body), 6454);
        CHECK(memcmp(f, DESK_MAC, 6) == 0);
        CHECK(memcmp(ip + 16, DESK, 4) == 0);
        CHECK(replies < 16);
        CHECK_EQ(artnet_parse_poll_reply(body + 8, len - 8u, &reply[replies++ % 16]), ARTNET_OK);
    }
}

static void run(uint32_t ms) {
    for (uint32_t end = now + ms; now != end; now++) {
        net_poll(enabled, now);
        for (int i = 0; i < sim.sent_count; i++) {
            uint8_t f[1600];
            memcpy(f, sim.sent[i].data, sizeof f);
            node_sent(f);
        }
        sim.sent_count = 0;
    }
}

static bool ip_is(const uint8_t ip[4]) { return memcmp(net_status().ip, ip, 4) == 0; }

static void send_artdmx(uint16_t universe, uint8_t value) {
    uint8_t data[512], b[ARTNET_DMX_MAX_SIZE];
    memset(data, value, sizeof data);
    struct artnet_dmx d = {0, 0, universe, 512, data};
    size_t len = artnet_build_dmx(&d, b, sizeof b);
    arrive_udp(MAC, net_status().ip, 6454, 6454, b, len);
}

static void send_sacn(uint8_t universe, uint8_t value, bool unicast) {
    static uint8_t sequence;
    uint8_t b[638] = {0};
    b[1] = 0x10; memcpy(b + 4, "ASC-E1.17", 9);
    sim_put16(b + 16, 0x726E); b[21] = 4;
    memset(b + 22, 1, 16);
    sim_put16(b + 38, 0x7258); b[43] = 2;
    b[108] = 120; b[111] = sequence++; b[114] = universe;
    sim_put16(b + 115, 0x720B); b[117] = 2; b[118] = 0xA1; b[122] = 1; sim_put16(b + 123, 513);
    memset(b + 126, value, 512);
    const uint8_t mac[6] = {1, 0, 0x5E, 0x7F, 0, universe}, ip[4] = {239, 255, 0, universe};
    if (unicast) arrive_udp(MAC, net_status().ip, 5568, 5568, b, sizeof b);
    else arrive_udp(mac, ip, 5568, 5568, b, sizeof b);
}

static void send_poll(void) {
    uint8_t b[ARTNET_POLL_SIZE];
    struct artnet_poll p = {0};
    artnet_build_poll(&p, b, sizeof b);
    replies = 0;
    arrive_udp(ALL, (const uint8_t[4]){10, 255, 255, 255}, 6454, 6454, b, sizeof b);
}

// --- The story ---

static void usb_mode_leaves_the_chip_in_reset(void) {
    run(1000);
    CHECK(sim.reset);
    CHECK_EQ(sim.transfers, 0);
}

static void chip_that_does_not_answer(void) {
    enabled = true;
    sim.missing = true;
    run(5000);
    CHECK(!net_status().chip);
    sim.missing = false;
    run(2000);
    CHECK(net_status().chip);
    CHECK(!net_status().link);
}

static void fixed_address_without_dhcp(void) {
    sim.link = true;
    run(14000);
    CHECK(discovers >= 2);
    CHECK(ip_is((const uint8_t[4]){0}));
    run(2000);
    CHECK(ip_is(FIXED));
    CHECK(!net_status().dhcp);
    send_artdmx(1, 11);
    run(5);
    CHECK_EQ(level[0], 11);
}

static void dhcp_server_turns_up_later(void) {
    int before = discovers;
    run(120000);
    CHECK(discovers > before);   // still asking
    CHECK(ip_is(FIXED));
    dhcp_server = true;
    run(70000);
    CHECK(ip_is(LEASE));
    CHECK(net_status().dhcp);
}

static void art_net_reaches_the_ports(void) {
    for (int p = 0; p < 5; p++) send_artdmx((uint16_t)(p + 1), (uint8_t)(20 + p));
    run(5);
    for (int p = 0; p < 5; p++) CHECK_EQ(level[p], 20 + p);
}

static void desk_finds_the_node(void) {
    send_poll();
    run(99);
    CHECK_EQ(replies, 0);
    run(20);
    CHECK_EQ(replies, 5);
    for (int p = 0; p < 5; p++) {
        CHECK_EQ(reply[p].bind_index, p + 1);
        CHECK(memcmp(reply[p].ip, LEASE, 4) == 0);
        CHECK(memcmp(reply[p].mac, MAC, 6) == 0);
    }
}

static void sacn_reaches_the_ports(void) {
    for (uint8_t p = 0; p < 5; p++) send_sacn(p + 1, 40 + p, false);
    run(5);
    for (int p = 0; p < 5; p++) CHECK_EQ(level[p], 40 + p);
    uint32_t skipped = net_status().skipped;
    send_sacn(9, 99, false);   // not one of ours: dropped in the driver
    run(5);
    CHECK_EQ(net_status().skipped, skipped + 1);
    send_sacn(2, 55, true);
    run(5);
    CHECK_EQ(level[1], 55);
}

static void switch_asks_who_listens(void) {
    joins = 0;
    const uint8_t query[8] = {0x11, 100, 0xEE, 0x9B}, all_hosts[4] = {224, 0, 0, 1};
    arrive_ip((const uint8_t[6]){1, 0, 0x5E, 0, 0, 1}, all_hosts, 2, query, 8);
    run(11000);
    CHECK_EQ(joins, 0x3E);   // universes 1 to 5
}

static void universe_changes(void) {
    joins = leaves = 0;
    struct artnet_address a = {.net_switch = 0x7F, .sub_switch = 0x7F, .bind_index = 2,
                               .sw_out = {0x89}, .acn_priority = 255};
    uint8_t b[ARTNET_ADDRESS_SIZE];
    artnet_build_address(&a, b, sizeof b);
    replies = 0;
    arrive_udp(MAC, LEASE, 6454, 6454, b, sizeof b);
    run(1000);
    CHECK_EQ(replies, 1);
    CHECK_EQ(leaves, 1u << 2);
    CHECK(joins & 1u << 9);
    send_sacn(9, 77, false);
    run(5);
    CHECK_EQ(level[1], 77);
}

static void full_load(void) {
    memset(levels_count, 0, sizeof levels_count);
    int overflows = sim.overflows;
    const uint8_t mine[5] = {1, 9, 3, 4, 5};
    for (int i = 0; i < 44; i++) {
        for (uint8_t p = 0; p < 5; p++) send_sacn(mine[p], (uint8_t)i, false);
        for (uint8_t u = 100; u < 115; u++) send_sacn(u, 0, false);   // other universes
        run(23);
    }
    for (int p = 0; p < 5; p++) CHECK_EQ(levels_count[p], 44);
    CHECK_EQ(sim.overflows, overflows);
}

static void cable_pulled_and_put_back(void) {
    sim.link = false;
    run(1000);
    CHECK(!net_status().link);
    sim.link = true;
    joins = 0;
    run(15000);
    CHECK(net_status().link);
    CHECK(ip_is(LEASE));
    CHECK(joins & 1u << 1);   // tells the switch again
    send_sacn(1, 88, false);
    run(5);
    CHECK_EQ(level[0], 88);
}

static void chip_crashes(void) {
    sim_reset(false);
    run(20000);
    CHECK(net_status().chip);
    send_sacn(1, 89, false);
    run(5);
    CHECK_EQ(level[0], 89);
}

static void rubbish_is_safe(void) {
    for (int i = 0; i < 20000; i++) {
        uint8_t f[200];
        size_t len = 60 + test_random() % 140;
        for (size_t j = 0; j < len; j++) f[j] = (uint8_t)test_random();
        memcpy(f, MAC, 6);
        f[12] = 8; f[13] = test_random() % 2 ? 0 : 6;
        if (f[13] == 0 && test_random() % 2) {
            f[14] = 0x45; sim_put16(f + 16, (uint16_t)(len - 14)); f[20] = f[21] = 0;
            f[23] = test_random() % 2 ? 17 : 2; memcpy(f + 30, LEASE, 4);
            sim_put16(f + 24, 0); sim_put16(f + 24, checksum(f + 14, 20));
        }
        uint8_t *p = test_exact_copy(f, len);
        sim_arrive(p, len);
        free(p);
        net_poll(true, now);
        sim.sent_count = 0;
        if (i % 10 == 0) now++;
    }
    send_sacn(1, 90, false);
    run(50);
    CHECK_EQ(level[0], 90);
}

static void back_to_usb_mode(void) {
    enabled = false;
    run(100);
    CHECK(sim.reset);
    CHECK(!net_status().link);
    enabled = true;
    run(15000);
    send_sacn(1, 91, false);
    run(5);
    CHECK_EQ(level[0], 91);
}

int main(void) {
    node_init(&node, &io, MAC);
    net_init(&hw, &node);
    RUN(usb_mode_leaves_the_chip_in_reset);
    RUN(chip_that_does_not_answer);
    RUN(fixed_address_without_dhcp);
    RUN(dhcp_server_turns_up_later);
    RUN(art_net_reaches_the_ports);
    RUN(desk_finds_the_node);
    RUN(sacn_reaches_the_ports);
    RUN(switch_asks_who_listens);
    RUN(universe_changes);
    RUN(full_load);
    RUN(cable_pulled_and_put_back);
    RUN(chip_crashes);
    RUN(rubbish_is_safe);
    RUN(back_to_usb_mode);
    return TEST_RESULT();
}
