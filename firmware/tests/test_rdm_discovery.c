// Discovery against simulated devices on a simulated line.
#include "rdm_discovery.h"
#include "test.h"

#define SRC 0x7FF000000001ull
#define MAX_DEVICES 64

enum behaviour {
    NORMAL,
    IGNORES_MUTE,        // never answers a mute
    MUTES_IN_NAME_ONLY,  // answers the mute but keeps answering discovery
};

struct device {
    rdm_uid uid;
    enum behaviour behaviour;
    bool muted;
    unsigned mutes;
};

enum collision_style {
    COLLISION_FLAGGED,   // the receiver notices something is wrong
    COLLISION_OR,        // readable bytes, mixed together
    COLLISION_FIRST_LOST // only the last answer is heard, shifted and cut
};

struct line {
    struct device devices[MAX_DEVICES];
    size_t count;
    enum collision_style style;
    unsigned loss_percent;   // answers that never arrive
    bool noise;              // everything looks like a collision
    unsigned requests;
    uint8_t last_transaction;
};

static void add(struct line *l, rdm_uid uid, enum behaviour b) {
    l->devices[l->count++] = (struct device){.uid = uid, .behaviour = b};
}

static enum rdm_line transact(void *ctx, enum rdm_expect expect, const uint8_t *req,
                              size_t req_len, uint8_t *resp, size_t resp_size,
                              size_t *resp_len) {
    struct line *l = ctx;
    struct rdm_msg m;

    CHECK_EQ(rdm_decode(req, req_len, &m), RDM_OK);
    CHECK_EQ(m.cc, RDM_DISCOVERY_COMMAND);
    CHECK_EQ(m.port_or_type, 2);
    CHECK(m.src == SRC);
    CHECK_EQ(*resp_len, 0);
    if (l->requests++ > 0) CHECK_EQ(m.transaction, (uint8_t)(l->last_transaction + 1));
    l->last_transaction = m.transaction;
    if (l->noise) return RDM_LINE_COLLISION;

    bool lost = test_random() % 100 < l->loss_percent;

    if (m.pid == RDM_PID_DISC_UN_MUTE) {
        CHECK_EQ(expect, RDM_EXPECT_NOTHING);
        if (!lost)
            for (size_t i = 0; i < l->count; i++)
                if (rdm_uid_matches(m.dest, l->devices[i].uid)) l->devices[i].muted = false;
        return RDM_LINE_TIMEOUT;
    }

    if (m.pid == RDM_PID_DISC_MUTE) {
        CHECK_EQ(expect, RDM_EXPECT_PACKET);
        for (size_t i = 0; i < l->count; i++) {
            struct device *d = &l->devices[i];
            if (d->uid != m.dest || d->behaviour == IGNORES_MUTE) continue;
            d->mutes++;
            d->muted = d->behaviour != MUTES_IN_NAME_ONLY;
            if (lost) return RDM_LINE_TIMEOUT;
            struct rdm_msg a = {
                .dest = m.src, .src = d->uid, .transaction = m.transaction,
                .port_or_type = RDM_ACK, .cc = RDM_DISCOVERY_COMMAND_RESPONSE,
                .pid = RDM_PID_DISC_MUTE, .pdl = 2,
            };
            *resp_len = rdm_encode(&a, resp, resp_size);
            return RDM_LINE_RESPONSE;
        }
        return RDM_LINE_TIMEOUT;
    }

    CHECK_EQ(m.pid, RDM_PID_DISC_UNIQUE_BRANCH);
    CHECK_EQ(expect, RDM_EXPECT_DUB);
    rdm_uid lower = 0, upper = 0;
    for (int i = 0; i < 6; i++) {
        lower = lower << 8 | m.pd[i];
        upper = upper << 8 | m.pd[6 + i];
    }
    CHECK(lower < upper);

    unsigned answers = 0;
    uint8_t mix[RDM_DUB_RESPONSE_SIZE] = {0}, one[RDM_DUB_RESPONSE_SIZE];
    for (size_t i = 0; i < l->count; i++) {
        struct device *d = &l->devices[i];
        if (d->muted || d->uid < lower || d->uid > upper) continue;
        answers++;
        rdm_dub_encode(d->uid, one);
        for (size_t j = 0; j < sizeof mix; j++) mix[j] |= one[j];
    }
    if (answers == 0 || lost) return RDM_LINE_TIMEOUT;
    if (answers > 1 && l->style == COLLISION_FLAGGED) return RDM_LINE_COLLISION;
    if (answers > 1 && l->style == COLLISION_FIRST_LOST) {
        memcpy(resp, one + 12, sizeof one - 12);
        *resp_len = sizeof one - 12;
        return RDM_LINE_RESPONSE;
    }
    memcpy(resp, mix, sizeof mix);
    *resp_len = sizeof mix;
    return RDM_LINE_RESPONSE;
}

static rdm_uid list[MAX_DEVICES];
static struct rdm_discovery disc;

static enum rdm_disc_status run(struct line *l) {
    enum rdm_disc_status s;
    unsigned steps = 0;
    do {
        unsigned before = l->requests;
        s = rdm_discovery_step(&disc, transact, l);
        CHECK(l->requests - before <= 1);   // one request per step
    } while (s == RDM_DISC_RUNNING && ++steps < 100000);
    CHECK(s != RDM_DISC_RUNNING);
    CHECK(disc.depth <= 49);
    return s;
}

static enum rdm_disc_status discover(struct line *l) {
    rdm_discovery_start(&disc, SRC, 2, list, MAX_DEVICES);
    return run(l);
}

static bool listed(rdm_uid uid) {
    int n = 0;
    for (size_t i = 0; i < disc.count; i++) n += list[i] == uid;
    CHECK(n <= 1);   // never twice
    return n == 1;
}

static void check_all_found(struct line *l) {
    CHECK_EQ(disc.count, l->count);
    for (size_t i = 0; i < l->count; i++) CHECK(listed(l->devices[i].uid));
}

static void no_devices(void) {
    struct line l = {0};
    CHECK_EQ(discover(&l), RDM_DISC_COMPLETE);
    CHECK_EQ(disc.count, 0);
    CHECK_EQ(l.requests, 3 + 3);   // un-mute and one range, three times each
    CHECK_EQ(rdm_discovery_step(&disc, transact, &l), RDM_DISC_COMPLETE);
    CHECK_EQ(l.requests, 6);       // a finished search sends nothing more
}

static void one_device(void) {
    struct line l = {0};
    add(&l, 0x123456789ABC, NORMAL);
    l.devices[0].muted = true;   // left over from before: the un-mute clears it
    CHECK_EQ(discover(&l), RDM_DISC_COMPLETE);
    check_all_found(&l);
    CHECK(l.devices[0].muted);
    CHECK_EQ(l.requests, 3 + 1 + 1 + 3);
}

static void devices_at_the_ends_of_the_range(void) {
    for (int both = 0; both < 3; both++) {
        struct line l = {0};
        if (both != 1) add(&l, 0x000000000000, NORMAL);
        if (both != 0) add(&l, RDM_UID_LAST_DEVICE, NORMAL);
        CHECK_EQ(discover(&l), RDM_DISC_COMPLETE);
        check_all_found(&l);
    }
}

// Neighbouring numbers collide all the way down to the last bit.
static void neighbours(void) {
    for (int style = 0; style < 3; style++) {
        struct line l = {.style = (enum collision_style)style};
        add(&l, 0x4D5000000010, NORMAL);
        add(&l, 0x4D5000000011, NORMAL);
        CHECK_EQ(discover(&l), RDM_DISC_COMPLETE);
        check_all_found(&l);
        struct line l2 = {.style = (enum collision_style)style};
        for (unsigned i = 0; i < 40; i++) add(&l2, 0x4D500000FFF0 + i, NORMAL);
        CHECK_EQ(discover(&l2), RDM_DISC_COMPLETE);
        check_all_found(&l2);
    }
}

static void several_colliding(void) {
    for (int round = 0; round < 60; round++) {
        struct line l = {.style = (enum collision_style)(round % 3)};
        size_t n = 2 + test_random() % (MAX_DEVICES - 1);
        while (l.count < n && l.count < MAX_DEVICES)
            add(&l, rdm_uid_make((uint16_t)(0x4D50 + test_random() % 3),
                                 test_random()), NORMAL);
        // Duplicates or broadcast numbers would be a fault in the test itself.
        for (size_t i = 0; i < l.count; i++) CHECK(!rdm_uid_is_broadcast(l.devices[i].uid));
        CHECK_EQ(discover(&l), RDM_DISC_COMPLETE);
        check_all_found(&l);
    }
}

static void lost_answers(void) {
    // 5 % of answers lost: each range is asked three times, so a miss is rare
    // but possible. The search must finish and almost always find everything.
    unsigned found = 0, total = 0;
    for (int round = 0; round < 50; round++) {
        struct line l = {.loss_percent = 5};
        for (int i = 0; i < 10; i++) add(&l, rdm_uid_make(0x4D50, test_random() >> 1), NORMAL);
        CHECK_EQ(discover(&l), RDM_DISC_COMPLETE);
        for (size_t i = 0; i < l.count; i++) found += listed(l.devices[i].uid);
        total += (unsigned)l.count;
    }
    CHECK(found * 100 >= total * 98);
}

static void device_that_ignores_mute(void) {
    for (int style = 0; style < 3; style++) {
        struct line l = {.style = (enum collision_style)style};
        add(&l, 0x4D5000000010, NORMAL);
        add(&l, 0x4D5000000011, IGNORES_MUTE);
        add(&l, 0x4D5000000012, NORMAL);
        add(&l, 0x123400000000, NORMAL);
        CHECK_EQ(discover(&l), RDM_DISC_COMPLETE);
        CHECK_EQ(disc.count, 3);   // it cannot be talked to, so it is left out
        CHECK(listed(0x4D5000000010) && listed(0x4D5000000012) && listed(0x123400000000));
        CHECK(l.requests < 2000);
    }
}

static void device_that_mutes_in_name_only(void) {
    for (int style = 0; style < 3; style++) {
        struct line l = {.style = (enum collision_style)style};
        add(&l, 0x4D5000000010, NORMAL);
        add(&l, 0x4D5000000011, MUTES_IN_NAME_ONLY);
        add(&l, 0x4D5000000012, NORMAL);
        add(&l, 0xFFFF00000000, MUTES_IN_NAME_ONLY);
        CHECK_EQ(discover(&l), RDM_DISC_COMPLETE);
        check_all_found(&l);
        CHECK(l.requests < 2000);
    }
}

static void noisy_line_gives_up(void) {
    struct line l = {.noise = true};
    CHECK_EQ(discover(&l), RDM_DISC_GAVE_UP);
    CHECK_EQ(disc.count, 0);
    CHECK(l.requests < 500);
}

static void list_full(void) {
    struct line l = {0};
    for (unsigned i = 0; i < 5; i++) add(&l, 0x4D5000000000 + i * 1000, NORMAL);
    rdm_uid *small = malloc(3 * sizeof *small);   // exact size: overruns are caught
    rdm_discovery_start(&disc, SRC, 2, small, 3);
    CHECK_EQ(run(&l), RDM_DISC_LIST_FULL);
    CHECK_EQ(disc.count, 3);
    free(small);
}

static void exactly_full_is_fine(void) {
    struct line l = {0};
    for (unsigned i = 0; i < 3; i++) add(&l, 0x4D5000000000 + i * 1000, NORMAL);
    rdm_discovery_start(&disc, SRC, 2, list, 3);
    CHECK_EQ(run(&l), RDM_DISC_COMPLETE);
    check_all_found(&l);
}

static void new_device_added_later(void) {
    struct line l = {0};
    add(&l, 0x4D5000000010, NORMAL);
    add(&l, 0x4D5000000020, NORMAL);
    CHECK_EQ(discover(&l), RDM_DISC_COMPLETE);
    size_t known = disc.count;
    unsigned mutes = l.devices[0].mutes;

    add(&l, 0x4D5000000015, NORMAL);
    rdm_discovery_start_incremental(&disc, SRC, 2, list, known, MAX_DEVICES);
    l.requests = 0;
    CHECK_EQ(run(&l), RDM_DISC_COMPLETE);
    check_all_found(&l);
    CHECK_EQ(l.devices[0].mutes, mutes);   // the known ones were left alone
    CHECK_EQ(l.requests, 1 + 1 + 3);
}

// A valid mute answer from the wrong device must not count.
static enum rdm_line impostor(void *ctx, enum rdm_expect expect, const uint8_t *req,
                              size_t req_len, uint8_t *resp, size_t resp_size,
                              size_t *resp_len) {
    enum rdm_line r = transact(ctx, expect, req, req_len, resp, resp_size, resp_len);
    if (expect == RDM_EXPECT_PACKET && r == RDM_LINE_RESPONSE) {
        struct rdm_msg m;
        CHECK_EQ(rdm_decode(resp, *resp_len, &m), RDM_OK);
        m.src++;
        *resp_len = rdm_encode(&m, resp, resp_size);
    }
    return r;
}

static void mute_answer_from_wrong_device(void) {
    struct line l = {0};
    add(&l, 0x4D5000000010, MUTES_IN_NAME_ONLY);
    rdm_discovery_start(&disc, SRC, 2, list, MAX_DEVICES);
    int steps = 0;
    while (rdm_discovery_step(&disc, impostor, &l) == RDM_DISC_RUNNING && ++steps < 100000) {}
    CHECK_EQ(disc.status, RDM_DISC_COMPLETE);
    CHECK_EQ(disc.count, 0);
}

static void bad_settings_do_not_hang(void) {
    struct line l = {0};
    rdm_discovery_start(&disc, SRC, 0, list, MAX_DEVICES);   // port IDs start at 1
    CHECK_EQ(rdm_discovery_step(&disc, transact, &l), RDM_DISC_GAVE_UP);
    CHECK_EQ(l.requests, 0);
}

int main(void) {
    RUN(no_devices);
    RUN(one_device);
    RUN(devices_at_the_ends_of_the_range);
    RUN(neighbours);
    RUN(several_colliding);
    RUN(lost_answers);
    RUN(device_that_ignores_mute);
    RUN(device_that_mutes_in_name_only);
    RUN(noisy_line_gives_up);
    RUN(list_full);
    RUN(exactly_full_is_fine);
    RUN(new_device_added_later);
    RUN(mute_answer_from_wrong_device);
    RUN(bad_settings_do_not_hang);
    return TEST_RESULT();
}
