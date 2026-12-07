#include "artnet.h"
#include "test.h"

static uint8_t levels[512];

// Feeds a parser every shortened copy and many damaged copies of a good
// packet, in exact-size blocks so the sanitizer catches any stray read.
#define ABUSE(parse, type, good, len, min_len)                               \
    do {                                                                     \
        static type out;                                                     \
        for (size_t cut = 0; cut < (len); cut++) {                           \
            uint8_t *p = test_exact_copy(good, cut);                         \
            CHECK_EQ(parse(p, cut, &out) == ARTNET_OK, cut >= (min_len));    \
            free(p);                                                         \
        }                                                                    \
        for (int i = 0; i < 5000; i++) {                                     \
            size_t cut = test_random() % ((len) + 1);                        \
            uint8_t *p = test_exact_copy(good, cut);                         \
            for (int k = 0; k < 4 && cut; k++)                               \
                p[test_random() % cut] = (uint8_t)test_random();             \
            parse(p, cut, &out);                                             \
            free(p);                                                         \
        }                                                                    \
        for (size_t i = 0; i < 8; i++) {                                     \
            uint8_t *p = test_exact_copy(good, len);                         \
            p[i] ^= 0x20;                                                    \
            CHECK_EQ(parse(p, len, &out), ARTNET_ERR_NOT_ARTNET);            \
            free(p);                                                         \
        }                                                                    \
        uint8_t *p = test_exact_copy(good, len);                             \
        p[9] = 0x99;                                                         \
        CHECK_EQ(parse(p, len, &out), ARTNET_ERR_OPCODE);                    \
        free(p);                                                             \
    } while (0)

static void opcodes(void) {
    const uint8_t pkt[10] = {'A', 'r', 't', '-', 'N', 'e', 't', 0, 0x00, 0x50};
    uint16_t op = 0;
    CHECK_EQ(artnet_get_opcode(pkt, 10, &op), ARTNET_OK);
    CHECK_EQ(op, ARTNET_OP_DMX);
    CHECK_EQ(artnet_get_opcode(pkt, 9, &op), ARTNET_ERR_SHORT);
    CHECK_EQ(artnet_get_opcode(pkt, 7, &op), ARTNET_ERR_NOT_ARTNET);
    CHECK_EQ(artnet_get_opcode(pkt, 0, &op), ARTNET_ERR_NOT_ARTNET);
    CHECK_EQ(artnet_port_address(0x7F, 0x0F, 0x0F), 0x7FFF);
    CHECK_EQ(artnet_port_address(1, 2, 3), 0x0123);
}

static void poll(void) {
    // The shortest form, as older software sends it.
    const uint8_t pkt[14] = {'A', 'r', 't', '-', 'N', 'e', 't', 0, 0x00, 0x20, 0, 14, 0x06, 0x10};
    struct artnet_poll p;
    CHECK_EQ(artnet_parse_poll(pkt, sizeof pkt, &p), ARTNET_OK);
    CHECK_EQ(p.flags, ARTNET_POLL_ON_CHANGE | ARTNET_POLL_DIAG);
    CHECK_EQ(p.diag_priority, 0x10);
    CHECK_EQ(p.target_top, 0);
    CHECK(artnet_poll_wants(&p, 0) && artnet_poll_wants(&p, 0x7FFF));

    uint8_t old[14];
    memcpy(old, pkt, 14);
    old[11] = 13;
    CHECK_EQ(artnet_parse_poll(old, 14, &p), ARTNET_ERR_VERSION);

    struct artnet_poll in = {ARTNET_POLL_TARGETED, 0x40, 0x0105, 0x0102, 0x1234, 0x5678}, out;
    uint8_t buf[64];
    size_t n = artnet_build_poll(&in, buf, sizeof buf);
    CHECK_EQ(n, 22);
    CHECK_EQ(buf[8], 0x00); CHECK_EQ(buf[9], 0x20); CHECK_EQ(buf[11], 14);
    CHECK_EQ(buf[14], 0x01); CHECK_EQ(buf[15], 0x05); CHECK_EQ(buf[17], 0x02);
    CHECK_EQ(artnet_parse_poll(buf, n, &out), ARTNET_OK);
    CHECK(memcmp(&in, &out, sizeof in) == 0);
    CHECK(!artnet_poll_wants(&out, 0x0101));
    CHECK(artnet_poll_wants(&out, 0x0102));
    CHECK(artnet_poll_wants(&out, 0x0105));
    CHECK(!artnet_poll_wants(&out, 0x0106));
    CHECK_EQ(artnet_build_poll(&in, buf, 21), 0);
    ABUSE(artnet_parse_poll, struct artnet_poll, buf, n, 14);
}

static struct artnet_poll_reply sample_reply(void) {
    struct artnet_poll_reply r = {
        .ip = {192, 168, 1, 50}, .firmware = 0x0102, .oem = 0xABCD,
        .status1 = ARTNET_STATUS1_INDICATORS_NORMAL | ARTNET_STATUS1_RDM, .esta = 0x7FF0,
        .port_name = "Port 3", .long_name = "Iridian Node",
        .good_output_a = {ARTNET_GOOD_OUTPUT_A_ACTIVE}, .acn_priority = 100,
        .style = ARTNET_STYLE_NODE, .mac = {1, 2, 3, 4, 5, 6}, .bind_ip = {192, 168, 1, 50},
        .status2 = ARTNET_STATUS2_15BIT | ARTNET_STATUS2_DHCP_CAPABLE,
        .good_output_b = {ARTNET_GOOD_OUTPUT_B_CONTINUOUS},
        .status3 = ARTNET_STATUS3_FAIL_PROGRAMMABLE, .default_uid = {6, 5, 4, 3, 2, 1},
        .user = 0x1122, .refresh_rate = 44, .queue_policy = 4,
    };
    artnet_poll_reply_set_output(&r, 0x0123, 3);
    artnet_poll_reply_set_report(&r, 1, 10042, "Power on tests passed");
    return r;
}

static void poll_reply(void) {
    struct artnet_poll_reply in = sample_reply(), out;
    uint8_t buf[300];
    memset(buf, 0xEE, sizeof buf);
    size_t n = artnet_build_poll_reply(&in, buf, sizeof buf);
    CHECK_EQ(n, 239);
    CHECK_EQ(buf[239], 0xEE);   // nothing written past the end
    // Byte positions counted from the Art-Net 4 field table.
    CHECK_EQ(buf[8], 0x00); CHECK_EQ(buf[9], 0x21);
    CHECK_EQ(buf[10], 192); CHECK_EQ(buf[13], 50);
    CHECK_EQ(buf[14], 0x36); CHECK_EQ(buf[15], 0x19);   // port 6454, low byte first
    CHECK_EQ(buf[16], 1); CHECK_EQ(buf[17], 2);
    CHECK_EQ(buf[18], 0x01); CHECK_EQ(buf[19], 0x02);   // net, sub-net
    CHECK_EQ(buf[20], 0xAB); CHECK_EQ(buf[21], 0xCD);
    CHECK_EQ(buf[23], 0xC2);
    CHECK_EQ(buf[24], 0xF0); CHECK_EQ(buf[25], 0x7F);   // ESTA, low byte first
    CHECK(strcmp((char *)buf + 26, "Port 3") == 0);
    CHECK(strcmp((char *)buf + 44, "Iridian Node") == 0);
    CHECK(strcmp((char *)buf + 108, "#0001 [0042] Power on tests passed") == 0);
    CHECK_EQ(buf[173], 1);
    CHECK_EQ(buf[174], 0x80); CHECK_EQ(buf[175], 0);
    CHECK_EQ(buf[182], 0x80);
    CHECK_EQ(buf[190], 0x03);
    CHECK_EQ(buf[194], 100);
    CHECK_EQ(buf[200], 0);
    CHECK_EQ(buf[201], 1); CHECK_EQ(buf[206], 6);
    CHECK_EQ(buf[211], 3);
    CHECK_EQ(buf[212], 0x0C);
    CHECK_EQ(buf[213], 0x40);
    CHECK_EQ(buf[217], 0x20);
    CHECK_EQ(buf[227], 44);
    CHECK_EQ(buf[228], 4);

    memset(&out, 0, sizeof out);
    CHECK_EQ(artnet_parse_poll_reply(buf, n, &out), ARTNET_OK);
    uint8_t again[239];
    CHECK_EQ(artnet_build_poll_reply(&out, again, sizeof again), 239);
    CHECK(memcmp(buf, again, 239) == 0);

    // An old 207-byte reply: the missing fields read as zero.
    memset(&out, 0xEE, sizeof out);
    CHECK_EQ(artnet_parse_poll_reply(buf, 207, &out), ARTNET_OK);
    CHECK_EQ(out.mac[5], 6);
    CHECK_EQ(out.bind_index, 0);
    CHECK_EQ(out.status2, 0);
    CHECK_EQ(out.queue_policy, 0);

    ABUSE(artnet_parse_poll_reply, struct artnet_poll_reply, buf, n, 207);
    buf[173] = 5;
    CHECK_EQ(artnet_parse_poll_reply(buf, n, &out), ARTNET_ERR_FIELD);
    in.num_ports = 5;
    CHECK_EQ(artnet_build_poll_reply(&in, buf, sizeof buf), 0);
    in.num_ports = 1;
    CHECK_EQ(artnet_build_poll_reply(&in, buf, 238), 0);
}

static void names_always_end(void) {
    struct artnet_poll_reply r = sample_reply();
    uint8_t buf[239];
    memset(r.port_name, 'x', sizeof r.port_name);   // no final zero
    memset(r.long_name, 'y', sizeof r.long_name);
    artnet_build_poll_reply(&r, buf, sizeof buf);
    CHECK_EQ(buf[26 + 16], 'x'); CHECK_EQ(buf[26 + 17], 0);
    CHECK_EQ(buf[44 + 62], 'y'); CHECK_EQ(buf[44 + 63], 0);
    memset(buf + 26, 'z', 18);
    CHECK_EQ(artnet_parse_poll_reply(buf, sizeof buf, &r), ARTNET_OK);
    CHECK_EQ(strlen(r.port_name), 17);
    char big[200];
    memset(big, 'w', sizeof big - 1);
    big[sizeof big - 1] = 0;
    artnet_poll_reply_set_report(&r, 0xFFFF, 4000000000u, big);
    CHECK(strlen(r.node_report) <= 63);
}

static void five_ports_make_five_replies(void) {
    struct artnet_poll_reply r = sample_reply();
    uint8_t buf[239];
    const uint16_t universes[5] = {0x0000, 0x000F, 0x0010, 0x0100, 0x7FFF};
    for (uint8_t p = 0; p < 5; p++) {
        artnet_poll_reply_set_output(&r, universes[p], (uint8_t)(p + 1));
        CHECK_EQ(artnet_build_poll_reply(&r, buf, sizeof buf), 239);
        CHECK_EQ(buf[211], p + 1);
        CHECK_EQ(artnet_port_address(buf[18], buf[19], buf[190]), universes[p]);
    }
}

static void dmx(void) {
    for (int i = 0; i < 512; i++) levels[i] = (uint8_t)(i * 7);
    struct artnet_dmx in = {9, 1, 0x0123, 512, levels}, out;
    uint8_t buf[ARTNET_DMX_MAX_SIZE + 10];
    size_t n = artnet_build_dmx(&in, buf, sizeof buf);
    CHECK_EQ(n, 530);
    CHECK_EQ(buf[8], 0x00); CHECK_EQ(buf[9], 0x50);
    CHECK_EQ(buf[10], 0); CHECK_EQ(buf[11], 14);
    CHECK_EQ(buf[12], 9); CHECK_EQ(buf[13], 1);
    CHECK_EQ(buf[14], 0x23); CHECK_EQ(buf[15], 0x01);
    CHECK_EQ(buf[16], 0x02); CHECK_EQ(buf[17], 0x00);
    CHECK_EQ(artnet_parse_dmx(buf, n, &out), ARTNET_OK);
    CHECK_EQ(out.sequence, 9);
    CHECK_EQ(out.physical, 1);
    CHECK_EQ(out.port_address, 0x0123);
    CHECK_EQ(out.length, 512);
    CHECK(memcmp(out.data, levels, 512) == 0);
    CHECK_EQ(artnet_parse_dmx(buf, n + 4, &out), ARTNET_OK);   // padding is allowed
    ABUSE(artnet_parse_dmx, struct artnet_dmx, buf, n, 530);
}

static void dmx_lengths(void) {
    uint8_t buf[ARTNET_DMX_MAX_SIZE];
    struct artnet_dmx in = {0, 0, 1, 512, levels}, out;
    artnet_build_dmx(&in, buf, sizeof buf);
    const struct { uint16_t length; enum artnet_result expected; } cases[] = {
        {0, ARTNET_ERR_FIELD}, {1, ARTNET_ERR_FIELD}, {2, ARTNET_OK}, {3, ARTNET_OK},
        {512, ARTNET_OK}, {513, ARTNET_ERR_FIELD}, {514, ARTNET_ERR_FIELD},
        {0xFFFF, ARTNET_ERR_FIELD},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        buf[16] = (uint8_t)(cases[i].length >> 8);
        buf[17] = (uint8_t)cases[i].length;
        CHECK_EQ(artnet_parse_dmx(buf, sizeof buf, &out), cases[i].expected);
    }
    buf[16] = 0; buf[17] = 100;
    CHECK_EQ(artnet_parse_dmx(buf, 118, &out), ARTNET_OK);
    CHECK_EQ(artnet_parse_dmx(buf, 117, &out), ARTNET_ERR_SHORT);
    buf[15] = 0x80;
    CHECK_EQ(artnet_parse_dmx(buf, 118, &out), ARTNET_ERR_FIELD);
    buf[15] = 0; buf[11] = 13;
    CHECK_EQ(artnet_parse_dmx(buf, 118, &out), ARTNET_ERR_VERSION);

    // Building an odd length pads to even without reading past the data.
    uint8_t *three = test_exact_copy((const uint8_t *)"\x01\x02\x03", 3);
    in.data = three;
    in.length = 3;
    CHECK_EQ(artnet_build_dmx(&in, buf, sizeof buf), 22);
    CHECK_EQ(buf[17], 4); CHECK_EQ(buf[20], 3); CHECK_EQ(buf[21], 0);
    CHECK_EQ(artnet_build_dmx(&in, buf, 21), 0);
    in.length = 0; CHECK_EQ(artnet_build_dmx(&in, buf, sizeof buf), 0);
    in.length = 513; CHECK_EQ(artnet_build_dmx(&in, buf, sizeof buf), 0);
    in.length = 3; in.port_address = 0x8000; CHECK_EQ(artnet_build_dmx(&in, buf, sizeof buf), 0);
    free(three);
}

static void sequence(void) {
    CHECK(artnet_sequence_ok(0, 5) && artnet_sequence_ok(5, 0));   // switched off
    CHECK(artnet_sequence_ok(5, 6));
    CHECK(artnet_sequence_ok(5, 5));    // a sender that never counts up
    CHECK(!artnet_sequence_ok(6, 5));
    CHECK(artnet_sequence_ok(255, 1));
    CHECK(!artnet_sequence_ok(1, 255));
    CHECK(!artnet_sequence_ok(100, 81));
    CHECK(artnet_sequence_ok(100, 80));   // so far back that the sender restarted
}

static void address(void) {
    struct artnet_address in = {
        .net_switch = 0x81, .bind_index = 2, .port_name = "Stage left",
        .long_name = "Iridian Node", .sw_in = {0x7F, 0x7F, 0x7F, 0x7F},
        .sw_out = {0x83, 0x7F, 0x7F, 0x7F}, .sub_switch = 0x82,
        .acn_priority = ARTNET_PRIORITY_NO_CHANGE, .command = ARTNET_AC_LED_LOCATE,
    }, out;
    uint8_t buf[120];
    size_t n = artnet_build_address(&in, buf, sizeof buf);
    CHECK_EQ(n, 107);
    CHECK_EQ(buf[9], 0x60); CHECK_EQ(buf[11], 14);
    CHECK_EQ(buf[12], 0x81); CHECK_EQ(buf[13], 2);
    CHECK(strcmp((char *)buf + 14, "Stage left") == 0);
    CHECK(strcmp((char *)buf + 32, "Iridian Node") == 0);
    CHECK_EQ(buf[96], 0x7F); CHECK_EQ(buf[100], 0x83);
    CHECK_EQ(buf[104], 0x82); CHECK_EQ(buf[105], 255); CHECK_EQ(buf[106], 4);
    memset(&out, 0, sizeof out);
    CHECK_EQ(artnet_parse_address(buf, n, &out), ARTNET_OK);
    CHECK(memcmp(&in, &out, sizeof in) == 0);
    ABUSE(artnet_parse_address, struct artnet_address, buf, n, 107);
    buf[105] = 200; CHECK_EQ(artnet_parse_address(buf, n, &out), ARTNET_OK);
    buf[105] = 201; CHECK_EQ(artnet_parse_address(buf, n, &out), ARTNET_ERR_FIELD);
    buf[105] = 255; buf[11] = 13; CHECK_EQ(artnet_parse_address(buf, n, &out), ARTNET_ERR_VERSION);
    buf[11] = 14;
    memset(buf + 14, 'x', 18);
    memset(buf + 32, 'y', 64);
    CHECK_EQ(artnet_parse_address(buf, n, &out), ARTNET_OK);
    CHECK_EQ(strlen(out.port_name), 17);
    CHECK_EQ(strlen(out.long_name), 63);
    CHECK_EQ(artnet_build_address(&in, buf, 106), 0);
}

static void address_apply(void) {
    struct artnet_address a = {.net_switch = 0x81, .sub_switch = 0x82, .sw_out = {0x83}};
    CHECK_EQ(artnet_address_apply(&a, 0x7FFF, 0x0004), 0x0123);
    a = (struct artnet_address){.net_switch = 0x7F, .sub_switch = 0x7F, .sw_out = {0x7F}};
    CHECK_EQ(artnet_address_apply(&a, 0x0456, 0x0004), 0x0456);   // no change
    a = (struct artnet_address){0};
    CHECK_EQ(artnet_address_apply(&a, 0x0456, 0x0004), 0x0004);   // back to default
    a = (struct artnet_address){.net_switch = 0x7F, .sub_switch = 0x7F, .sw_out = {0x8A}};
    CHECK_EQ(artnet_address_apply(&a, 0x0456, 0x0004), 0x045A);   // universe only
    a = (struct artnet_address){.net_switch = 0xFF, .sub_switch = 0xFF, .sw_out = {0xFF}};
    CHECK_EQ(artnet_address_apply(&a, 0, 0), 0x7FFF);             // never past 15 bits
}

int main(void) {
    RUN(opcodes);
    RUN(poll);
    RUN(poll_reply);
    RUN(names_always_end);
    RUN(five_ports_make_five_replies);
    RUN(dmx);
    RUN(dmx_lengths);
    RUN(sequence);
    RUN(address);
    RUN(address_apply);
    return TEST_RESULT();
}
