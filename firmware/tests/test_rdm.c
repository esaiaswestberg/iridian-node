#include "rdm.h"
#include "test.h"

// The example packet in E1.20 table 6-6.
static const uint8_t EXAMPLE[27] = {
    0xCC, 0x01, 0x19, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xCB, 0xA9, 0x87, 0x65, 0x43,
    0x21, 0x00, 0x01, 0x00, 0x00, 0x00, 0x20, 0x00, 0x30, 0x01, 0x04, 0x06, 0x6A,
};

static const struct rdm_msg EXAMPLE_MSG = {
    .dest = 0x123456789ABC, .src = 0xCBA987654321, .port_or_type = 1,
    .cc = RDM_GET_COMMAND, .pid = 0x0030, .pdl = 1, .pd = {0x04},
};

static void fix_checksum(uint8_t *buf) {
    uint16_t s = 0;
    for (int i = 0; i < buf[2]; i++) s = (uint16_t)(s + buf[i]);
    buf[buf[2]] = (uint8_t)(s >> 8);
    buf[buf[2] + 1] = (uint8_t)s;
}

static void uids(void) {
    rdm_uid u = rdm_uid_make(0x1234, 0x56789ABC);
    CHECK(u == 0x123456789ABCull);
    CHECK_EQ(rdm_uid_manufacturer(u), 0x1234);
    CHECK_EQ(rdm_uid_device(u), 0x56789ABC);
    CHECK(!rdm_uid_is_broadcast(u));
    CHECK(!rdm_uid_is_broadcast(RDM_UID_LAST_DEVICE));
    CHECK(rdm_uid_is_broadcast(RDM_UID_BROADCAST_ALL));
    CHECK(rdm_uid_is_broadcast(rdm_uid_make(0x1234, 0xFFFFFFFF)));
    CHECK(rdm_uid_matches(u, u));
    CHECK(!rdm_uid_matches(u, u + 1));
    CHECK(rdm_uid_matches(RDM_UID_BROADCAST_ALL, u));
    CHECK(rdm_uid_matches(rdm_uid_make(0x1234, 0xFFFFFFFF), u));
    CHECK(!rdm_uid_matches(rdm_uid_make(0x1235, 0xFFFFFFFF), u));
}

static void encode_standard_example(void) {
    uint8_t buf[RDM_MAX_PACKET];
    CHECK_EQ(rdm_encode(&EXAMPLE_MSG, buf, sizeof buf), sizeof EXAMPLE);
    CHECK(memcmp(buf, EXAMPLE, sizeof EXAMPLE) == 0);
}

static void decode_standard_example(void) {
    struct rdm_msg m;
    CHECK_EQ(rdm_decode(EXAMPLE, sizeof EXAMPLE, &m), RDM_OK);
    CHECK(m.dest == EXAMPLE_MSG.dest && m.src == EXAMPLE_MSG.src);
    CHECK_EQ(m.transaction, 0);
    CHECK_EQ(m.port_or_type, 1);
    CHECK_EQ(m.message_count, 0);
    CHECK_EQ(m.sub_device, 0);
    CHECK_EQ(m.cc, RDM_GET_COMMAND);
    CHECK_EQ(m.pid, 0x0030);
    CHECK_EQ(m.pdl, 1);
    CHECK_EQ(m.pd[0], 4);
}

static void every_data_length_round_trips(void) {
    for (int pdl = 0; pdl <= RDM_MAX_PD; pdl++) {
        struct rdm_msg in = {
            .dest = 0xCBA987654321, .src = 0x123456789ABC, .transaction = 0xA5,
            .port_or_type = RDM_ACK_OVERFLOW, .message_count = 3, .sub_device = 0x0102,
            .cc = RDM_SET_COMMAND_RESPONSE, .pid = 0x8123, .pdl = (uint8_t)pdl,
        }, out;
        for (int i = 0; i < pdl; i++) in.pd[i] = (uint8_t)test_random();
        uint8_t buf[RDM_MAX_PACKET];
        size_t n = rdm_encode(&in, buf, sizeof buf);
        CHECK_EQ(n, 26 + pdl);
        CHECK_EQ(rdm_decode(buf, n, &out), RDM_OK);
        CHECK(out.dest == in.dest && out.src == in.src);
        CHECK_EQ(out.transaction, 0xA5);
        CHECK_EQ(out.port_or_type, RDM_ACK_OVERFLOW);
        CHECK_EQ(out.message_count, 3);
        CHECK_EQ(out.sub_device, 0x0102);
        CHECK_EQ(out.cc, RDM_SET_COMMAND_RESPONSE);
        CHECK_EQ(out.pid, 0x8123);
        CHECK_EQ(out.pdl, pdl);
        CHECK(memcmp(out.pd, in.pd, (size_t)pdl) == 0);
    }
}

static void encode_refuses(void) {
    uint8_t buf[RDM_MAX_PACKET];
    struct rdm_msg m = EXAMPLE_MSG;
    CHECK_EQ(rdm_encode(&m, buf, 26), 0);   // does not fit
    m.pdl = 232; CHECK_EQ(rdm_encode(&m, buf, sizeof buf), 0);
    m = EXAMPLE_MSG; m.dest = 1ull << 48; CHECK_EQ(rdm_encode(&m, buf, sizeof buf), 0);
    m = EXAMPLE_MSG; m.src = RDM_UID_BROADCAST_ALL; CHECK_EQ(rdm_encode(&m, buf, sizeof buf), 0);
    m = EXAMPLE_MSG; m.port_or_type = 0; CHECK_EQ(rdm_encode(&m, buf, sizeof buf), 0);
    m = EXAMPLE_MSG; m.cc = 0x22; CHECK_EQ(rdm_encode(&m, buf, sizeof buf), 0);
    m = EXAMPLE_MSG; m.cc = RDM_GET_COMMAND_RESPONSE; m.port_or_type = 4;
    CHECK_EQ(rdm_encode(&m, buf, sizeof buf), 0);
}

static void every_single_bit_error_is_caught(void) {
    for (size_t bit = 0; bit < sizeof EXAMPLE * 8; bit++) {
        uint8_t buf[sizeof EXAMPLE];
        struct rdm_msg m;
        memcpy(buf, EXAMPLE, sizeof buf);
        buf[bit / 8] ^= (uint8_t)(1 << (bit % 8));
        CHECK(rdm_decode(buf, sizeof buf, &m) != RDM_OK);
    }
}

static void decode_refuses(void) {
    uint8_t buf[sizeof EXAMPLE + 8];
    struct rdm_msg m;
#define RESET() do { memset(buf, 0, sizeof buf); memcpy(buf, EXAMPLE, sizeof EXAMPLE); } while (0)
    RESET(); buf[26] ^= 1; CHECK_EQ(rdm_decode(buf, 27, &m), RDM_ERR_CHECKSUM);
    RESET(); buf[24] ^= 1; CHECK_EQ(rdm_decode(buf, 27, &m), RDM_ERR_CHECKSUM);
    RESET(); buf[0] = 0x00; CHECK_EQ(rdm_decode(buf, 27, &m), RDM_ERR_START_CODE);
    RESET(); buf[1] = 0x02; CHECK_EQ(rdm_decode(buf, 27, &m), RDM_ERR_START_CODE);
    RESET(); buf[2] = 23; CHECK_EQ(rdm_decode(buf, 27, &m), RDM_ERR_LENGTH);
    RESET(); buf[2] = 255; CHECK_EQ(rdm_decode(buf, 27, &m), RDM_ERR_SHORT);
    // Good checksum, wrong contents.
    RESET(); buf[23] = 0; fix_checksum(buf); CHECK_EQ(rdm_decode(buf, 27, &m), RDM_ERR_LENGTH);
    RESET(); buf[23] = 2; fix_checksum(buf); CHECK_EQ(rdm_decode(buf, 27, &m), RDM_ERR_LENGTH);
    RESET(); buf[20] = 0x99; fix_checksum(buf); CHECK_EQ(rdm_decode(buf, 27, &m), RDM_ERR_FIELD);
    RESET(); buf[16] = 0; fix_checksum(buf); CHECK_EQ(rdm_decode(buf, 27, &m), RDM_ERR_FIELD);
    // Noise after the packet is fine.
    RESET(); buf[27] = 0xFF; CHECK_EQ(rdm_decode(buf, 30, &m), RDM_OK);
#undef RESET
}

static void truncated_and_random_input_is_safe(void) {
    struct rdm_msg m;
    rdm_uid uid;
    for (size_t n = 0; n < sizeof EXAMPLE; n++) {
        uint8_t *p = test_exact_copy(EXAMPLE, n);
        CHECK_EQ(rdm_decode(p, n, &m), RDM_ERR_SHORT);
        free(p);
    }
    for (int i = 0; i < 20000; i++) {
        uint8_t buf[300];
        size_t n = test_random() % sizeof buf;
        for (size_t j = 0; j < n; j++) buf[j] = (uint8_t)test_random();
        if (n > 1) { buf[0] = RDM_SC; buf[1] = RDM_SC_SUB_MESSAGE; }
        if (n > 23 && i % 2) {   // right up to the checksum
            buf[2] = (uint8_t)(24 + buf[23] % 232);
            buf[23] = (uint8_t)(buf[2] - 24);
            if (n >= (size_t)buf[2] + 2) fix_checksum(buf);
        }
        uint8_t *p = test_exact_copy(buf, n);
        rdm_decode(p, n, &m);
        rdm_dub_decode(p, n, &uid);
        free(p);
    }
    CHECK(1);
}

static void matching_responses(void) {
    struct rdm_msg req = EXAMPLE_MSG, resp = EXAMPLE_MSG;
    req.transaction = resp.transaction = 9;
    resp.dest = req.src;
    resp.src = req.dest;
    resp.cc = RDM_GET_COMMAND_RESPONSE;
    CHECK(rdm_is_response_to(&req, &resp));
    struct rdm_msg r;
    r = resp; r.transaction = 8; CHECK(!rdm_is_response_to(&req, &r));
    r = resp; r.src++; CHECK(!rdm_is_response_to(&req, &r));
    r = resp; r.dest++; CHECK(!rdm_is_response_to(&req, &r));
    r = resp; r.pid++; CHECK(!rdm_is_response_to(&req, &r));
    r = resp; r.cc = RDM_SET_COMMAND_RESPONSE; CHECK(!rdm_is_response_to(&req, &r));
    CHECK(!rdm_is_response_to(&req, &req));
    req.pid = RDM_PID_QUEUED_MESSAGE;   // may be answered with any parameter
    CHECK(rdm_is_response_to(&req, &resp));
    r = resp; r.cc = RDM_SET_COMMAND_RESPONSE; CHECK(rdm_is_response_to(&req, &r));
    r = resp; r.cc = RDM_DISCOVERY_COMMAND_RESPONSE; CHECK(!rdm_is_response_to(&req, &r));
}

static void discovery_requests(void) {
    struct rdm_msg m;
    uint8_t buf[RDM_MAX_PACKET];
    rdm_make_disc_unique_branch(&m, 0x7FF000000001, 3, 42, 0x000102030405, 0xFFFFFFFFFFFE);
    CHECK_EQ(rdm_encode(&m, buf, sizeof buf), 38);
    static const uint8_t expected[36] = {
        0xCC, 0x01, 0x24, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        0x7F, 0xF0, 0x00, 0x00, 0x00, 0x01, 42, 3, 0, 0, 0,
        0x10, 0x00, 0x01, 0x0C,
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFE,
    };
    CHECK(memcmp(buf, expected, sizeof expected) == 0);

    rdm_make_disc_mute(&m, 0x7FF000000001, 1, 7, 0x123456789ABC);
    CHECK_EQ(rdm_encode(&m, buf, sizeof buf), 26);
    CHECK_EQ(buf[20], 0x10); CHECK_EQ(buf[22], 0x02); CHECK_EQ(buf[23], 0); CHECK_EQ(buf[8], 0xBC);
    rdm_make_disc_un_mute(&m, 0x7FF000000001, 1, 8, RDM_UID_BROADCAST_ALL);
    CHECK_EQ(rdm_encode(&m, buf, sizeof buf), 26);
    CHECK_EQ(buf[22], 0x03); CHECK_EQ(buf[3], 0xFF);
}

static void mute_responses(void) {
    struct rdm_mute_info info;
    struct rdm_msg m = {
        .cc = RDM_DISCOVERY_COMMAND_RESPONSE, .pid = RDM_PID_DISC_MUTE, .pdl = 2,
        .pd = {0x00, 0x0A},
    };
    CHECK(rdm_parse_mute_response(&m, &info));
    CHECK_EQ(info.control, RDM_CONTROL_SUB_DEVICE | RDM_CONTROL_PROXIED_DEVICE);
    CHECK(!info.has_binding);
    m.pid = RDM_PID_DISC_UN_MUTE;
    m.pdl = 8;
    static const uint8_t binding[6] = {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC};
    memcpy(m.pd + 2, binding, 6);
    CHECK(rdm_parse_mute_response(&m, &info));
    CHECK(info.has_binding && info.binding == 0x123456789ABCull);
    m.pdl = 7; CHECK(!rdm_parse_mute_response(&m, &info));
    m.pdl = 0; CHECK(!rdm_parse_mute_response(&m, &info));
    m.pdl = 2; m.pid = RDM_PID_DISC_UNIQUE_BRANCH; CHECK(!rdm_parse_mute_response(&m, &info));
    m.pid = RDM_PID_DISC_MUTE; m.cc = RDM_DISCOVERY_COMMAND;
    CHECK(!rdm_parse_mute_response(&m, &info));
}

// Worked out by hand from E1.20 table 7-1: all but the checksum.
static const uint8_t DUB[20] = {
    0xFE, 0xFE, 0xFE, 0xFE, 0xFE, 0xFE, 0xFE, 0xAA,
    0xBA, 0x57, 0xBE, 0x75, 0xFE, 0x57, 0xFA, 0x7D, 0xBA, 0xDF, 0xBE, 0xFD,
};

static void dub_format(void) {
    uint8_t buf[RDM_DUB_RESPONSE_SIZE];
    rdm_uid uid;
    CHECK_EQ(RDM_DUB_RESPONSE_SIZE, 24);
    rdm_dub_encode(0x123456789ABC, buf);
    // 0x12|0xAA=0xBA 0x12|0x55=0x57, 0x34: 0xBE 0x75, 0x56: 0xFE 0x57,
    // 0x78: 0xFA 0x7D, 0x9A: 0xBA 0xDF, 0xBC: 0xBE 0xFD
    CHECK(memcmp(buf, DUB, 20) == 0);
    unsigned s = 0;
    for (int i = 8; i < 20; i++) s += DUB[i];
    CHECK_EQ(buf[20], (s >> 8) | 0xAA);
    CHECK_EQ(buf[21], (s >> 8) | 0x55);
    CHECK_EQ(buf[22], (s & 0xFF) | 0xAA);
    CHECK_EQ(buf[23], (s & 0xFF) | 0x55);
    // Any number of preamble bytes may be lost on the way.
    for (size_t skip = 0; skip <= 7; skip++) {
        uint8_t *p = test_exact_copy(buf + skip, 24 - skip);
        uid = 0;
        CHECK_EQ(rdm_dub_decode(p, 24 - skip, &uid), RDM_OK);
        CHECK(uid == 0x123456789ABCull);
        free(p);
    }
}

static void dub_refuses(void) {
    uint8_t good[RDM_DUB_RESPONSE_SIZE], buf[RDM_DUB_RESPONSE_SIZE + 1];
    rdm_uid uid;
    rdm_dub_encode(0x123456789ABC, good);
    for (size_t n = 0; n < sizeof good; n++) {
        uint8_t *p = test_exact_copy(good, n);
        CHECK(rdm_dub_decode(p, n, &uid) != RDM_OK);
        free(p);
    }
    for (size_t bit = 7 * 8; bit < sizeof good * 8; bit++) {
        memcpy(buf, good, sizeof good);
        buf[bit / 8] ^= (uint8_t)(1 << (bit % 8));
        CHECK(rdm_dub_decode(buf, sizeof good, &uid) != RDM_OK);
    }
    // Eight preamble bytes is one too many.
    buf[0] = 0xFE;
    memcpy(buf + 1, good, sizeof good);
    CHECK_EQ(rdm_dub_decode(buf, sizeof buf, &uid), RDM_ERR_START_CODE);
    // A device cannot have a broadcast UID.
    rdm_dub_encode(RDM_UID_BROADCAST_ALL, good);
    CHECK_EQ(rdm_dub_decode(good, sizeof good, &uid), RDM_ERR_FIELD);
}

static void dub_collisions_are_noticed(void) {
    for (int i = 0; i < 5000; i++) {
        uint8_t a[24], b[24], mix_or[24], mix_and[24];
        rdm_uid ua = ((rdm_uid)test_random() << 16) | (test_random() & 0xFFFE);
        rdm_uid ub = i % 2 ? ua ^ (1ull << (1 + test_random() % 47))   // one bit apart
                           : ((rdm_uid)test_random() << 16) | (test_random() & 0xFFFE);
        rdm_uid got;
        if (ua == ub) continue;
        rdm_dub_encode(ua, a);
        rdm_dub_encode(ub, b);
        for (int j = 0; j < 24; j++) { mix_or[j] = a[j] | b[j]; mix_and[j] = a[j] & b[j]; }
        CHECK(rdm_dub_decode(mix_or, 24, &got) != RDM_OK || got == ua || got == ub);
        CHECK(rdm_dub_decode(mix_and, 24, &got) != RDM_OK || got == ua || got == ub);
    }
}

int main(void) {
    RUN(uids);
    RUN(encode_standard_example);
    RUN(decode_standard_example);
    RUN(every_data_length_round_trips);
    RUN(encode_refuses);
    RUN(every_single_bit_error_is_caught);
    RUN(decode_refuses);
    RUN(truncated_and_random_input_is_safe);
    RUN(matching_responses);
    RUN(discovery_requests);
    RUN(mute_responses);
    RUN(dub_format);
    RUN(dub_refuses);
    RUN(dub_collisions_are_noticed);
    return TEST_RESULT();
}
