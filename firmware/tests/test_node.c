#include "node.h"
#include "test.h"

static struct node n;
static uint32_t now;
static uint32_t random_value;

// What the node did.
static struct {
    int count, terminated, loss_set;
    uint8_t first;
    size_t len;
    struct signal_loss_config loss;
    uint16_t universe;
} out[DMX_NUM_PORTS];
static struct { uint8_t ip[4]; struct artnet_poll_reply reply; } sent[64];
static int sent_count;

static void io_send(const uint8_t ip[4], const uint8_t *buf, size_t len) {
    CHECK(sent_count < 64);
    memcpy(sent[sent_count].ip, ip, 4);
    CHECK_EQ(artnet_parse_poll_reply(buf, len, &sent[sent_count].reply), ARTNET_OK);
    sent_count++;
}
static void io_levels(int p, const uint8_t *slots, size_t len, uint32_t at) {
    CHECK_EQ(at, now);
    out[p].count++;
    out[p].len = len;
    out[p].first = len ? slots[0] : 0;
}
static void io_terminated(int p) { out[p].terminated++; }
static void io_set_loss(int p, struct signal_loss_config c) { out[p].loss = c; out[p].loss_set++; }
static void io_universe(int p, uint16_t u) { out[p].universe = u; }
static uint32_t io_random(void) { return random_value; }

static const struct node_io io = {io_send, io_levels, io_terminated, io_set_loss,
                                  io_universe, io_random};
static const uint8_t MAC[6] = {0x00, 0x04, 0xA3, 0x12, 0x34, 0x56};
static const uint8_t IP[4] = {10, 0, 0, 5};
static const uint8_t DESK_A[4] = {10, 0, 0, 100}, DESK_B[4] = {10, 0, 0, 200};

static void begin(void) {
    memset(out, 0, sizeof out);
    sent_count = 0;
    now = 1000000;
    random_value = 0;
    node_init(&n, &io, MAC);
    node_set_address(&n, IP, true);
}

static void art(const uint8_t from[4], uint16_t universe, uint8_t level, uint8_t sequence) {
    uint8_t data[512], buf[ARTNET_DMX_MAX_SIZE];
    memset(data, level, sizeof data);
    struct artnet_dmx d = {sequence, 0, universe, 512, data};
    node_artnet(&n, from, buf, artnet_build_dmx(&d, buf, sizeof buf), now);
}

// An sACN packet, built separately from the code under test.
static struct { uint8_t cid, priority, sequence, options, start_code; } S;
static void acn(uint16_t universe, uint8_t level) {
    uint8_t b[126 + 100] = {0};
    b[1] = 0x10;
    memcpy(b + 4, "ASC-E1.17", 9);
    b[16] = 0x70; b[17] = 210; b[21] = 4;
    memset(b + 22, S.cid, 16);
    b[38] = 0x70; b[39] = 188; b[43] = 2;
    b[108] = S.priority; b[111] = S.sequence++; b[112] = S.options;
    b[113] = (uint8_t)(universe >> 8); b[114] = (uint8_t)universe;
    b[115] = 0x70; b[116] = 111; b[117] = 2; b[118] = 0xA1; b[122] = 1; b[124] = 101;
    b[125] = S.start_code;
    memset(b + 126, level, 100);
    node_sacn(&n, b, sizeof b, now);
}
static void acn_from(uint8_t cid, uint8_t priority, uint16_t universe, uint8_t level) {
    S.cid = cid; S.priority = priority; S.options = 0; S.start_code = 0;
    acn(universe, level);
}

static void each_universe_reaches_its_port(void) {
    for (int sacn = 0; sacn < 2; sacn++) {
        begin();
        for (int p = 0; p < DMX_NUM_PORTS; p++) {
            if (sacn) acn_from(1, 100, (uint16_t)(p + 1), (uint8_t)(50 + p));
            else art(DESK_A, (uint16_t)(p + 1), (uint8_t)(50 + p), 0);
        }
        for (int p = 0; p < DMX_NUM_PORTS; p++) {
            CHECK_EQ(out[p].count, 1);
            CHECK_EQ(out[p].first, 50 + p);
            CHECK_EQ(out[p].len, sacn ? 100 : 512);
        }
        acn_from(1, 100, 6, 1);
        art(DESK_A, 0, 1, 0);
        art(DESK_A, 6, 1, 0);
        for (int p = 0; p < DMX_NUM_PORTS; p++) CHECK_EQ(out[p].count, 1);
    }
}

static void two_ports_may_share_a_universe(void) {
    begin();
    n.port[3].universe = 1;
    for (uint8_t i = 1; i <= 10; i++) acn_from(1, 100, 1, i);
    CHECK_EQ(out[0].count, 10);
    CHECK_EQ(out[3].count, 10);
    CHECK_EQ(out[3].first, 10);
}

static void late_packets_are_dropped(void) {
    begin();
    art(DESK_A, 1, 10, 50);
    art(DESK_A, 1, 20, 51);
    art(DESK_A, 1, 30, 50);
    CHECK_EQ(out[0].first, 20);
    begin();
    S.sequence = 50; acn_from(1, 100, 1, 10);
    acn_from(1, 100, 1, 20);
    S.sequence = 50; acn_from(1, 100, 1, 30);
    CHECK_EQ(out[0].first, 20);
}

// Two senders at once: the one that should win does, whoever came first.
static void winner(void (*a)(uint8_t level), void (*b)(uint8_t level), uint8_t winning) {
    for (int order = 0; order < 2; order++) {
        begin();
        for (int i = 0; i < 20; i++) {
            if (order) b(2);
            a(1);
            if (!order) b(2);
            now += 25;
            if (i > 0) CHECK_EQ(out[0].first, winning);
        }
    }
}
static void art_a(uint8_t l) { art(DESK_A, 1, l, 0); }
static void art_b(uint8_t l) { art(DESK_B, 1, l, 0); }
static void acn1(uint8_t l) { acn_from(1, 100, 1, l); }
static void acn2(uint8_t l) { acn_from(2, 100, 1, l); }
static void acn2_high(uint8_t l) { acn_from(2, 101, 1, l); }
static void acn2_low(uint8_t l) { acn_from(2, 99, 1, l); }

static void who_wins(void) {
    winner(art_a, art_b, 1);       // lowest IP address
    winner(acn1, acn2, 1);         // lowest CID
    winner(acn1, acn2_high, 2);    // priority comes first
    winner(acn1, acn2_low, 1);
    winner(art_a, acn2, 2);        // sACN on a tie
    winner(art_a, acn2_low, 1);
}

static void next_sender_takes_over(void) {
    begin();
    acn2_high(1);
    now += 2499; acn1(2); CHECK_EQ(out[0].first, 1);
    now += 1;    acn1(2); CHECK_EQ(out[0].first, 2);   // sACN is lost after 2.5 s
    begin();
    art_a(1);
    now += 9999; art_b(2); CHECK_EQ(out[0].first, 1);
    now += 1;    art_b(2); CHECK_EQ(out[0].first, 2);
    begin();
    acn2_high(1);
    acn2_low(1);   // the winner lowers its own priority
    acn1(2);
    CHECK_EQ(out[0].first, 2);
}

static void sender_that_restarts_is_heard(void) {
    begin();
    S.sequence = 100; acn1(1);
    now += 3000;
    S.sequence = 95; acn1(2);
    CHECK_EQ(out[0].first, 2);
}

static void terminated(void) {
    begin();
    acn1(1);
    S.cid = 9; S.priority = 100; S.options = 0x40; acn(1, 0);   // another sender's end
    CHECK_EQ(out[0].terminated, 0);
    S.sequence = 1; S.cid = 1;
    begin();
    acn1(1);
    S.options = 0x40;
    acn(1, 99); acn(1, 99); acn(1, 99);
    CHECK_EQ(out[0].terminated, 1);
    CHECK_EQ(out[0].first, 1);   // its levels are ignored
    acn2(7);
    CHECK_EQ(out[0].first, 7);   // the next sender need not wait
}

static void other_data_is_ignored(void) {
    begin();
    acn1(5);
    S.options = 0x80; acn(1, 99);                    // preview
    S.options = 0; S.start_code = 0xDD; acn(1, 99);  // per-channel priority
    CHECK_EQ(out[0].count, 1);
    S.cid = 0; S.priority = 200; acn(1, 99);   // must not make it the sender
    acn1(6);
    CHECK_EQ(out[0].first, 6);
}

static void loss_timeout_follows_the_protocol(void) {
    begin();
    art_a(1);
    CHECK_EQ(out[0].loss.timeout_ms, 10000);
    for (int i = 0; i < 5; i++) acn1(1);
    CHECK_EQ(out[0].loss.timeout_ms, 2500);
    CHECK_EQ(out[0].loss.mode, SIGNAL_LOSS_HOLD);
    CHECK_EQ(out[0].loss_set, 2);   // only on a change
}

static void poll(const uint8_t from[4], uint8_t flags, uint16_t bottom, uint16_t top) {
    uint8_t buf[ARTNET_POLL_SIZE];
    struct artnet_poll p = {.flags = flags, .target_top = top, .target_bottom = bottom};
    node_artnet(&n, from, buf, artnet_build_poll(&p, buf, sizeof buf), now);
}

static void poll_reply(void) {
    begin();
    art_a(1);
    random_value = 12345;   // waits 345 ms
    poll(DESK_A, 0, 0, 0);
    now += 344; node_tick(&n, now); CHECK_EQ(sent_count, 0);
    now += 1;   node_tick(&n, now); CHECK_EQ(sent_count, 5);
    node_tick(&n, now);             CHECK_EQ(sent_count, 5);
    for (int p = 0; p < 5; p++) {
        struct artnet_poll_reply *r = &sent[p].reply;
        CHECK(memcmp(sent[p].ip, DESK_A, 4) == 0);
        CHECK(memcmp(r->ip, IP, 4) == 0);
        CHECK(memcmp(r->mac, MAC, 6) == 0);
        CHECK_EQ(r->bind_index, p + 1);
        CHECK_EQ(r->num_ports, 1);
        CHECK_EQ(artnet_port_address(r->net_switch, r->sub_switch, r->sw_out[0]), p + 1);
        CHECK_EQ(r->port_types[0], 0x80);
        CHECK_EQ(r->good_output_a[0], p == 0 ? 0x80 : 0);   // only port 1 has data
        CHECK_EQ(r->status2, 0x1E);   // sACN, 15 bit, DHCP capable and in use
        CHECK(strcmp(r->long_name, "Iridian Node 123456") == 0);
        CHECK_EQ(r->port_name[12], '1' + p);
    }
}

static void poll_targeted_and_repeated(void) {
    begin();
    poll(DESK_A, ARTNET_POLL_TARGETED, 2, 3);
    poll(DESK_A, ARTNET_POLL_TARGETED, 3, 4);
    poll(DESK_B, ARTNET_POLL_TARGETED, 50, 60);
    node_tick(&n, now);
    CHECK_EQ(sent_count, 3);   // ports 2, 3 and 4, once each
    CHECK_EQ(sent[0].reply.bind_index, 2);
}

static void no_address_no_reply(void) {
    begin();
    node_set_address(&n, (const uint8_t[4]){0}, false);
    poll(DESK_A, 0, 0, 0);
    node_tick(&n, now);
    CHECK_EQ(sent_count, 0);
}

static void poll_flood(void) {
    begin();
    random_value = 500;
    for (int i = 0; i < 100; i++) poll((uint8_t[4]){10, 0, 1, (uint8_t)i}, 0, 0, 0);
    now += 500;
    node_tick(&n, now);
    CHECK_EQ(sent_count, NODE_MAX_REPLIES * 5);
}

static struct artnet_address change(uint8_t bind) {
    // 0x7F: no change
    return (struct artnet_address){.net_switch = 0x7F, .sub_switch = 0x7F, .bind_index = bind,
                                   .sw_out = {0x7F, 0x7F, 0x7F, 0x7F}, .acn_priority = 255};
}
static void send_change(const struct artnet_address *a) {
    uint8_t buf[ARTNET_ADDRESS_SIZE];
    node_artnet(&n, DESK_B, buf, artnet_build_address(a, buf, sizeof buf), now);
}

static void address_changes_one_port(void) {
    begin();
    struct artnet_address a = change(3);
    a.net_switch = 0x81; a.sub_switch = 0x82; a.sw_out[0] = 0x83;
    strcpy(a.port_name, "Front truss");
    send_change(&a);
    CHECK_EQ(n.port[2].universe, 0x123);
    CHECK_EQ(out[2].universe, 0x123);
    CHECK_EQ(n.port[0].universe, 1);
    CHECK_EQ(sent_count, 1);   // answered at once
    CHECK(memcmp(sent[0].ip, DESK_B, 4) == 0);
    CHECK_EQ(sent[0].reply.bind_index, 3);
    CHECK(strcmp(sent[0].reply.port_name, "Front truss") == 0);
    art(DESK_A, 3, 9, 0);      CHECK_EQ(out[2].count, 0);
    art(DESK_A, 0x123, 9, 0);  CHECK_EQ(out[2].count, 1);
    a = change(3);             // nothing to change
    send_change(&a);
    CHECK_EQ(n.port[2].universe, 0x123);
    a.net_switch = a.sub_switch = a.sw_out[0] = 0;   // back to the default
    send_change(&a);
    CHECK_EQ(n.port[2].universe, 3);
    a = change(6);             // we have no sixth port
    send_change(&a);
    CHECK_EQ(sent_count, 3);
}

static void address_commands(void) {
    begin();
    struct artnet_address a = change(1);
    a.command = ARTNET_AC_FAIL_ZERO; send_change(&a);
    CHECK_EQ(out[0].loss.mode, SIGNAL_LOSS_FADE);
    CHECK_EQ(out[0].loss.fade_ms, 0);
    CHECK_EQ(sent[0].reply.status3, 0x60);
    a.command = ARTNET_AC_FAIL_HOLD; send_change(&a);
    CHECK_EQ(out[0].loss.mode, SIGNAL_LOSS_HOLD);
    a.command = ARTNET_AC_ACN_SEL0; send_change(&a);
    art_a(5); CHECK_EQ(out[0].count, 0);
    acn1(6);  CHECK_EQ(out[0].first, 6);
    a.command = ARTNET_AC_ARTNET_SEL0; send_change(&a);
    acn1(7);  CHECK_EQ(out[0].first, 6);
    art_a(8); CHECK_EQ(out[0].first, 8);
    a.command = ARTNET_AC_CLEAR_OP0; send_change(&a);
    CHECK_EQ(out[0].first, 0);
    CHECK_EQ(out[0].len, 512);
}

static void fallback_address(void) {
    uint8_t ip[4];
    node_fallback_ip(MAC, ip);
    CHECK(ip[0] == 2 && ip[1] == 0x11 && ip[2] == 0x34 && ip[3] == 0x56);
}

static void clock_wraps(void) {
    begin();
    now = UINT32_MAX - 100;
    random_value = 500;
    art_a(1);
    poll(DESK_A, 0, 0, 0);
    node_tick(&n, now); CHECK_EQ(sent_count, 0);
    now += 499; node_tick(&n, now); CHECK_EQ(sent_count, 0);
    now += 1;   node_tick(&n, now); CHECK_EQ(sent_count, 5);
    art_b(2);
    CHECK_EQ(out[0].first, 1);
}

static void rubbish_is_safe(void) {
    begin();
    uint8_t good[3][600];
    size_t len[3];
    struct artnet_poll p = {0};
    struct artnet_address a = change(1);
    static uint8_t data[512];
    struct artnet_dmx d = {1, 0, 1, 512, data};
    len[0] = artnet_build_poll(&p, good[0], 600);
    len[1] = artnet_build_address(&a, good[1], 600);
    len[2] = artnet_build_dmx(&d, good[2], 600);
    for (int i = 0; i < 30000; i++) {
        int k = i % 3;
        size_t cut = test_random() % (len[k] + 1);
        uint8_t *b = test_exact_copy(good[k], cut);
        for (int j = 0; j < 3 && cut > 10; j++) b[10 + test_random() % (cut - 10)] = (uint8_t)test_random();
        node_artnet(&n, DESK_A, b, cut, now);
        node_sacn(&n, b, cut, now);
        free(b);
        now += 10;
        node_tick(&n, now);
        sent_count = 0;
    }
}

int main(void) {
    RUN(each_universe_reaches_its_port);
    RUN(two_ports_may_share_a_universe);
    RUN(late_packets_are_dropped);
    RUN(who_wins);
    RUN(next_sender_takes_over);
    RUN(sender_that_restarts_is_heard);
    RUN(terminated);
    RUN(other_data_is_ignored);
    RUN(loss_timeout_follows_the_protocol);
    RUN(poll_reply);
    RUN(poll_targeted_and_repeated);
    RUN(no_address_no_reply);
    RUN(poll_flood);
    RUN(address_changes_one_port);
    RUN(address_commands);
    RUN(fallback_address);
    RUN(clock_wraps);
    RUN(rubbish_is_safe);
    return TEST_RESULT();
}
