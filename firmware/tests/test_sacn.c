#include "sacn.h"
#include "test.h"

static void put16(uint8_t *p, unsigned v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

// Builds a data packet byte by byte, separately from the code under test.
static size_t make(uint8_t *buf, unsigned universe, unsigned slots) {
    size_t total = 126 + slots;
    memset(buf, 0, total);
    buf[1] = 0x10;
    memcpy(buf + 4, "ASC-E1.17", 9);
    put16(buf + 16, 0x7000 | (110 + slots));
    buf[21] = 4;
    for (int i = 0; i < 16; i++) buf[22 + i] = (uint8_t)(0xC0 + i);
    put16(buf + 38, 0x7000 | (88 + slots));
    buf[43] = 2;
    memcpy(buf + 44, "Test desk", 9);
    buf[108] = 100;
    buf[111] = 77;
    put16(buf + 113, universe);
    put16(buf + 115, 0x7000 | (11 + slots));
    buf[117] = 2;
    buf[118] = 0xA1;
    buf[122] = 1;
    put16(buf + 123, slots + 1);
    for (unsigned i = 0; i < slots; i++) buf[126 + i] = (uint8_t)(i * 3);
    return total;
}

static uint8_t buf[SACN_MAX_PACKET + 10];
static struct sacn_data d;

static void full_packet(void) {
    size_t n = make(buf, 0x0102, 512);
    CHECK_EQ(n, 638);
    CHECK_EQ(buf[16], 0x72); CHECK_EQ(buf[17], 0x6E);   // the usual full-size value
    CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_OK);
    CHECK_EQ(d.cid[0], 0xC0); CHECK_EQ(d.cid[15], 0xCF);
    CHECK(strcmp(d.source_name, "Test desk") == 0);
    CHECK_EQ(d.priority, 100);
    CHECK_EQ(d.sync_address, 0);
    CHECK_EQ(d.sequence, 77);
    CHECK_EQ(d.universe, 0x0102);
    CHECK_EQ(d.start_code, 0);
    CHECK_EQ(d.slot_count, 512);
    CHECK(d.slots == buf + 126);
    CHECK(!d.preview && !d.terminated && !d.force_sync);
    CHECK_EQ(sacn_parse_data(buf, n + 5, &d), SACN_OK);   // extra bytes are ignored
}

static void every_slot_count(void) {
    for (unsigned s = 0; s <= 512; s++) {
        size_t n = make(buf, 1, s);
        CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_OK);
        CHECK_EQ(d.slot_count, s);
    }
    size_t n = make(buf, 1, 512);
    put16(buf + 123, 514);
    CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_ERR_FIELD);
    put16(buf + 123, 0);
    CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_ERR_FIELD);
}

static void options(void) {
    size_t n = make(buf, 1, 4);
    buf[112] = 0x80; sacn_parse_data(buf, n, &d); CHECK(d.preview && !d.terminated && !d.force_sync);
    buf[112] = 0x40; sacn_parse_data(buf, n, &d); CHECK(!d.preview && d.terminated && !d.force_sync);
    buf[112] = 0x20; sacn_parse_data(buf, n, &d); CHECK(!d.preview && !d.terminated && d.force_sync);
    buf[125] = 0xDD; CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_OK); CHECK_EQ(d.start_code, 0xDD);
    buf[109] = 0x12; buf[110] = 0x34; sacn_parse_data(buf, n, &d); CHECK_EQ(d.sync_address, 0x1234);
}

static void field_ranges(void) {
    size_t n = make(buf, 1, 4);
    CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_OK);
    put16(buf + 113, 63999); CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_OK);
    put16(buf + 113, 64000); CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_ERR_FIELD);
    put16(buf + 113, 0); CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_ERR_FIELD);
    put16(buf + 113, 1);
    buf[108] = 200; CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_OK);
    buf[108] = 201; CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_ERR_FIELD);
    buf[108] = 0; CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_OK);
    memset(buf + 44, 'x', 64);   // name with no final zero
    CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_OK);
    CHECK_EQ(strlen(d.source_name), 63);
}

static void every_fixed_byte_is_checked(void) {
    // Any change to these bytes must make the packet invalid.
    static const struct { size_t from, to; } fixed[] = {
        {0, 21}, {38, 43}, {115, 124},
    };
    for (size_t r = 0; r < 3; r++)
        for (size_t i = fixed[r].from; i <= fixed[r].to; i++)
            for (int bit = 0; bit < 8; bit++) {
                size_t n = make(buf, 1, 100);
                buf[i] ^= (uint8_t)(1 << bit);
                CHECK(sacn_parse_data(buf, n, &d) != SACN_OK);
            }
}

static void errors(void) {
    size_t n = make(buf, 1, 100);
    buf[4] = 'X'; CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_ERR_NOT_SACN);
    n = make(buf, 1, 100);
    buf[17] ^= 1; CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_ERR_LENGTH);
    n = make(buf, 1, 100);
    buf[39] ^= 1; CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_ERR_LENGTH);
    n = make(buf, 1, 100);
    buf[116] ^= 1; CHECK_EQ(sacn_parse_data(buf, n, &d), SACN_ERR_LENGTH);
    n = make(buf, 1, 100);
    buf[21] = 8;   // sync or universe discovery, which are shorter
    CHECK_EQ(sacn_parse_data(buf, 49, &d), SACN_ERR_NOT_DATA);
}

static void truncated_and_damaged_input_is_safe(void) {
    size_t n = make(buf, 1, 512);
    for (size_t k = 0; k < n; k++) {
        uint8_t *p = test_exact_copy(buf, k);
        CHECK(sacn_parse_data(p, k, &d) != SACN_OK);
        free(p);
    }
    for (int i = 0; i < 20000; i++) {
        size_t k = test_random() % (n + 1);
        uint8_t *p = test_exact_copy(buf, k);
        for (int j = 0; j < 4 && k; j++) p[test_random() % k] = (uint8_t)test_random();
        if (sacn_parse_data(p, k, &d) == SACN_OK) {
            // Whatever was accepted must lie inside the packet.
            CHECK(d.slots + d.slot_count <= p + k);
        }
        free(p);
    }
}

static void sequence(void) {
    CHECK(sacn_sequence_ok(5, 6));
    CHECK(!sacn_sequence_ok(5, 5));
    CHECK(!sacn_sequence_ok(6, 5));
    CHECK(sacn_sequence_ok(255, 0));
    CHECK(!sacn_sequence_ok(0, 255));
    CHECK(!sacn_sequence_ok(100, 81));   // 19 behind: late
    CHECK(sacn_sequence_ok(100, 80));    // 20 behind: the sender restarted
    CHECK(sacn_sequence_ok(0, 127));
    CHECK(sacn_sequence_ok(0, 128));
}

static void multicast(void) {
    uint8_t ip[4];
    CHECK(sacn_multicast_ip(1, ip));
    CHECK(ip[0] == 239 && ip[1] == 255 && ip[2] == 0 && ip[3] == 1);
    CHECK(sacn_multicast_ip(63999, ip));
    CHECK(ip[2] == 249 && ip[3] == 255);
    CHECK(!sacn_multicast_ip(0, ip));
    CHECK(!sacn_multicast_ip(64000, ip));
}

int main(void) {
    RUN(full_packet);
    RUN(every_slot_count);
    RUN(options);
    RUN(field_ranges);
    RUN(every_fixed_byte_is_checked);
    RUN(errors);
    RUN(truncated_and_damaged_input_is_safe);
    RUN(sequence);
    RUN(multicast);
    return TEST_RESULT();
}
