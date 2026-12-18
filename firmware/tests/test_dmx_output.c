#include "dmx_output.h"
#include "test.h"

// Fake hardware that checks, on every call, that the board is treated right.
static struct fake {
    bool power, sending, stuck;
    enum dmx_line line;
    uint64_t power_us, start_us, end_us;
    const uint8_t *frame;
    uint8_t copy[DMX_FRAME_SIZE];   // what the frame held when it started
    int starts;
    // RDM
    size_t len;                     // of the packet being sent, or sent last
    int rdm_starts;
    bool listening, heard_break;
    uint64_t listen_us;
    uint8_t reply[RDM_MAX_PACKET + 8];
    size_t reply_len, reply_read;
    uint32_t reply_delay_us;        // from the start of listening to the first byte
    bool reply_break;
    void (*responder)(struct fake *f);   // makes the reply from the request
} fake[DMX_NUM_PORTS];
static uint64_t now;
static int lock_depth;

static uint32_t packet_us(size_t len) {
    struct dmx_timing t = DMX_TIMING_DEFAULT;
    return dmx_frame_us(&t, len - 1);
}

static uint32_t frame_us(void) { return packet_us(DMX_FRAME_SIZE); }

static void finish(struct fake *f) {
    if (f->sending && !f->stuck && now >= f->start_us + packet_us(f->len)) {
        f->sending = false;
        f->end_us = f->start_us + packet_us(f->len);
        CHECK(memcmp(f->frame, f->copy, f->len) == 0);   // unchanged meanwhile
    }
}

static bool was_discovery(const struct fake *f) {
    return f->copy[0] == RDM_SC && f->copy[20] == RDM_DISCOVERY_COMMAND &&
           f->copy[22] == RDM_PID_DISC_UNIQUE_BRANCH;
}

static void fake_power(int p, bool on) {
    CHECK_EQ(lock_depth, 0);
    CHECK(fake[p].power != on);
    CHECK_EQ(fake[p].line, DMX_LINE_RELEASED);   // never feed an unpowered chip
    fake[p].power = on;
    fake[p].power_us = now;
}

static void fake_line(int p, enum dmx_line line) {
    CHECK_EQ(lock_depth, 0);
    if (line != DMX_LINE_RELEASED) {
        CHECK(fake[p].power);
        CHECK(now - fake[p].power_us >= DMX_SETTLE_US);
    }
    CHECK(!fake[p].listening);
    if (line == DMX_LINE_DRIVEN) CHECK_EQ(fake[p].line, DMX_LINE_IDLE);
    else fake[p].sending = false;
    fake[p].line = line;
}

static void fake_start(int p, const uint8_t *frame, size_t len) {
    struct fake *f = &fake[p];
    finish(f);
    CHECK_EQ(lock_depth, 0);
    CHECK_EQ(f->line, DMX_LINE_DRIVEN);
    CHECK(!f->sending);
    CHECK(!f->listening);
    CHECK(now - f->end_us >= DMX_MIN_GAP_US);
    if (f->len && was_discovery(f)) CHECK(now - f->end_us >= RDM_DISCOVERY_GAP_US);
    if (frame[0] == RDM_SC) {
        CHECK(len >= RDM_MIN_PACKET && len <= RDM_MAX_PACKET);
        CHECK_EQ(len, frame[2] + 2);
        f->rdm_starts++;
    } else {
        CHECK_EQ(len, DMX_FRAME_SIZE);
        f->starts++;
    }
    memcpy(f->copy, frame, len);
    f->frame = frame;
    f->len = len;
    f->start_us = now;
    f->sending = true;
}

static void fake_rx_begin(int p) {
    struct fake *f = &fake[p];
    finish(f);
    CHECK_EQ(lock_depth, 0);
    CHECK_EQ(f->line, DMX_LINE_IDLE);
    CHECK(!f->sending && !f->listening);
    CHECK_EQ(f->copy[0], RDM_SC);
    CHECK(now - f->end_us < 100);   // an answer may start after 176 us
    f->listening = true;
    f->listen_us = now;
    f->reply_read = 0;
    f->heard_break = false;
    if (f->responder) f->responder(f);
}

static size_t fake_rx_read(int p, uint8_t *buf, size_t size, bool *bad) {
    struct fake *f = &fake[p];
    CHECK(f->listening);
    uint64_t first = f->listen_us + f->reply_delay_us;
    if (!f->reply_len || now < first) return 0;
    if (f->reply_break && !f->heard_break) {
        *bad = true;
        f->heard_break = true;
    }
    size_t arrived = (size_t)((now - first) / DMX_SLOT_US), n = 0;
    if (arrived > f->reply_len) arrived = f->reply_len;
    while (f->reply_read < arrived && n < size) buf[n++] = f->reply[f->reply_read++];
    return n;
}

static void fake_rx_end(int p) {
    CHECK(fake[p].listening);
    fake[p].listening = false;
}

static bool fake_busy(int p) {
    finish(&fake[p]);
    return fake[p].sending;
}

static void fake_lock(void) { CHECK_EQ(lock_depth++, 0); }
static void fake_unlock(void) { CHECK_EQ(--lock_depth, 0); }

static const struct dmx_hw hw = {fake_power, fake_line, fake_start, fake_busy,
                                 fake_rx_begin, fake_rx_read, fake_rx_end,
                                 fake_lock, fake_unlock};
static struct dmx_output port[DMX_NUM_PORTS];
static const struct signal_loss_config HOLD = {SIGNAL_LOSS_HOLD, 1000, 500};
static const struct signal_loss_config FADE = {SIGNAL_LOSS_FADE, 1000, 500};
static const struct signal_loss_config STOP = {SIGNAL_LOSS_STOP, 1000, 500};

static void begin(struct signal_loss_config config) {
    memset(fake, 0, sizeof fake);
    now = 5000000;
    for (int p = 0; p < DMX_NUM_PORTS; p++) dmx_output_init(&port[p], &hw, p, config);
}

static void run_us(uint64_t us) {
    for (uint64_t end = now + us; now < end; now += 7)
        for (int p = 0; p < DMX_NUM_PORTS; p++) dmx_output_poll(&port[p], now);
}

static bool fill(int p, uint8_t level) {
    uint8_t slots[DMX_SLOTS];
    memset(slots, level, sizeof slots);
    return dmx_output_write(&port[p], 0, slots, sizeof slots, (uint32_t)(now / 1000));
}

static void off_until_enabled(void) {
    begin(HOLD);
    fill(0, 100);
    run_us(100000);
    for (int p = 0; p < DMX_NUM_PORTS; p++) {
        CHECK(!fake[p].power);
        CHECK_EQ(fake[p].starts, 0);
    }
}

static void dark_until_data(void) {
    begin(HOLD);
    dmx_output_enable(&port[0], true);
    run_us(100000);
    CHECK(fake[0].starts > 0);
    for (int i = 0; i < DMX_FRAME_SIZE; i++) CHECK_EQ(fake[0].copy[i], 0);
    CHECK_EQ(dmx_output_status(&port[0]).signal, SIGNAL_NONE);
    CHECK(!fake[1].power);   // the others stay off
}

static void five_ports_at_full_rate(void) {
    begin(HOLD);
    for (int p = 0; p < DMX_NUM_PORTS; p++) dmx_output_enable(&port[p], true);
    run_us(100000);
    int before[DMX_NUM_PORTS];
    for (int p = 0; p < DMX_NUM_PORTS; p++) {
        before[p] = fake[p].starts;
        fill(p, (uint8_t)(10 + p));
    }
    run_us(10000000);
    for (int p = 0; p < DMX_NUM_PORTS; p++) {
        int frames = fake[p].starts - before[p];
        CHECK(frames >= 435 && frames <= 437);   // 43.6 a second
        CHECK_EQ(fake[p].copy[0], 0);
        CHECK_EQ(fake[p].copy[1], 10 + p);       // each port has its own data
        CHECK_EQ(fake[p].copy[512], 10 + p);
        CHECK_EQ(dmx_output_status(&port[p]).stalls, 0);
    }
}

static void new_levels_go_out_in_the_next_frame(void) {
    begin(HOLD);
    dmx_output_enable(&port[0], true);
    run_us(100000);
    for (int i = 0; i < 100; i++) {
        uint8_t level = (uint8_t)(i + 1);
        fill(0, level);
        run_us(2 * 23200);   // the frame being sent, and the next
        CHECK_EQ(fake[0].copy[1], level);
    }
}

static void rejected_data_changes_nothing(void) {
    begin(HOLD);
    dmx_output_enable(&port[0], true);
    fill(0, 50);
    run_us(100000);
    uint8_t slots[DMX_SLOTS + 1] = {0};
    CHECK(!dmx_output_write(&port[0], 0xCC, slots, 512, 0));
    CHECK(!dmx_output_write(&port[0], 0, slots, 513, 0));
    run_us(100000);
    CHECK_EQ(fake[0].copy[1], 50);
}

static void signal_loss(void) {
    begin(HOLD);
    dmx_output_enable(&port[0], true);
    fill(0, 200);
    run_us(3000000);
    CHECK_EQ(fake[0].copy[1], 200);
    CHECK_EQ(dmx_output_status(&port[0]).signal, SIGNAL_HOLDING);

    begin(FADE);
    dmx_output_enable(&port[0], true);
    fill(0, 200);
    run_us(1250000);
    CHECK(fake[0].copy[1] > 80 && fake[0].copy[1] < 120);   // half-way
    run_us(1000000);
    CHECK_EQ(fake[0].copy[1], 0);
    int starts = fake[0].starts;
    run_us(100000);
    CHECK(fake[0].starts > starts);   // blackout still sends
}

static void stop_and_start_again(void) {
    begin(STOP);
    dmx_output_enable(&port[0], true);
    fill(0, 200);
    run_us(1100000);
    CHECK_EQ(fake[0].line, DMX_LINE_IDLE);
    CHECK(fake[0].power);
    CHECK(!dmx_output_status(&port[0]).sending);
    int starts = fake[0].starts;
    run_us(1000000);
    CHECK_EQ(fake[0].starts, starts);
    fill(0, 90);
    run_us(3000);
    CHECK_EQ(fake[0].starts, starts + 1);
    CHECK_EQ(fake[0].copy[1], 90);
    run_us(30000);
    CHECK(dmx_output_status(&port[0]).sending);

    dmx_output_terminated(&port[0]);
    run_us(50000);
    CHECK_EQ(fake[0].line, DMX_LINE_IDLE);

    dmx_output_terminated(&port[0]);   // data after the end wins
    fill(0, 91);
    run_us(50000);
    CHECK_EQ(fake[0].line, DMX_LINE_DRIVEN);
    CHECK_EQ(fake[0].copy[1], 91);
}

static void setting_changed_while_running(void) {
    begin(HOLD);
    dmx_output_enable(&port[0], true);
    fill(0, 200);
    run_us(2000000);
    dmx_output_set_config(&port[0], STOP);
    run_us(50000);
    CHECK_EQ(fake[0].line, DMX_LINE_IDLE);
}

static void switched_off_at_any_moment(void) {
    begin(HOLD);
    for (int i = 0; i < 400; i++) {
        dmx_output_enable(&port[0], true);
        run_us(test_random() % 70000);
        dmx_output_enable(&port[0], false);
        run_us(7);
        CHECK(!fake[0].power);   // at once, even in mid-frame
        CHECK_EQ(fake[0].line, DMX_LINE_RELEASED);
        CHECK(!dmx_output_status(&port[0]).powered);
        run_us(test_random() % 1000);
    }
    dmx_output_enable(&port[0], true);
    run_us(100000);
    CHECK(fake[0].starts > 0);
}

static void old_data_is_not_shown_as_new(void) {
    begin(FADE);
    fill(0, 200);          // arrives while the port is off
    run_us(60000000);      // a minute ago
    dmx_output_enable(&port[0], true);
    run_us(100000);
    CHECK(fake[0].starts > 0);
    CHECK_EQ(fake[0].copy[1], 0);
    CHECK_EQ(dmx_output_status(&port[0]).signal, SIGNAL_BLACKOUT);
}

static void stuck_frame_is_retried(void) {
    begin(HOLD);
    dmx_output_enable(&port[0], true);
    dmx_output_enable(&port[1], true);
    fill(0, 70);
    run_us(100000);
    fake[0].stuck = true;
    int others = fake[1].starts;
    run_us(200000);
    CHECK(fake[1].starts - others >= 8);   // the other port carries on
    fake[0].stuck = false;
    run_us(200000);
    CHECK(dmx_output_status(&port[0]).stalls > 0);
    int starts = fake[0].starts;
    run_us(100000);
    CHECK(fake[0].starts - starts >= 4);
    CHECK_EQ(fake[0].copy[1], 70);
}

// --- RDM ---

#define SRC 0x7FF000000001ull
#define DEVICE 0x7FF0000000AAull

static size_t get_request(uint8_t *buf, rdm_uid dest) {
    struct rdm_msg m = {.dest = dest, .src = SRC, .transaction = 9, .port_or_type = 1,
                        .cc = RDM_GET_COMMAND, .pid = RDM_PID_DEVICE_INFO};
    return rdm_encode(&m, buf, RDM_MAX_PACKET);
}

static size_t get_answer(uint8_t *buf) {
    struct rdm_msg m = {.dest = SRC, .src = DEVICE, .transaction = 9, .port_or_type = RDM_ACK,
                        .cc = RDM_GET_COMMAND_RESPONSE, .pid = RDM_PID_DEVICE_INFO, .pdl = 19};
    return rdm_encode(&m, buf, RDM_MAX_PACKET);
}

static void sending_port(void) {
    begin(HOLD);
    dmx_output_enable(&port[0], true);
    fill(0, 40);
    run_us(100000);
}

// Runs until the request is over. Returns how long that took.
static uint64_t wait_result(enum rdm_line *line, uint8_t *resp, size_t *len) {
    uint64_t from = now;
    *len = 0;
    while (!dmx_output_rdm_result(&port[0], line, resp, RDM_MAX_PACKET, len) &&
           now - from < 3000000)
        run_us(7);
    return now - from;
}

static void rdm_request_and_answer(void) {
    uint8_t req[RDM_MAX_PACKET], resp[RDM_MAX_PACKET];
    enum rdm_line line;
    size_t len;
    sending_port();
    size_t req_len = get_request(req, DEVICE);
    fake[0].reply_len = get_answer(fake[0].reply);
    fake[0].reply_break = true;
    fake[0].reply_delay_us = 300;
    int frames = fake[0].starts;

    CHECK(!dmx_output_rdm_result(&port[0], &line, resp, sizeof resp, &len));   // none yet
    CHECK(dmx_output_rdm_request(&port[0], RDM_EXPECT_PACKET, req, req_len));
    CHECK(!dmx_output_rdm_request(&port[0], RDM_EXPECT_PACKET, req, req_len));   // one at a time
    uint64_t took = wait_result(&line, resp, &len);
    CHECK_EQ(line, RDM_LINE_RESPONSE);
    CHECK_EQ(len, fake[0].reply_len);
    CHECK(memcmp(resp, fake[0].reply, len) == 0);
    CHECK(memcmp(fake[0].copy, req, req_len) == 0);
    CHECK_EQ(fake[0].rdm_starts, 1);
    CHECK(took < 2 * frame_us());   // the frame under way, the request, the answer
    CHECK(!fake[0].listening);

    run_us(100000);                 // DMX carries on, with the same levels
    CHECK(fake[0].starts - frames >= 4);
    CHECK_EQ(fake[0].copy[1], 40);
    CHECK_EQ(fake[0].rdm_starts, 1);
    CHECK(dmx_output_rdm_request(&port[0], RDM_EXPECT_PACKET, req, req_len));   // free again
}

static void rdm_no_answer(void) {
    uint8_t req[RDM_MAX_PACKET], resp[RDM_MAX_PACKET];
    enum rdm_line line;
    size_t len;
    sending_port();
    size_t req_len = get_request(req, DEVICE);
    CHECK(dmx_output_rdm_request(&port[0], RDM_EXPECT_PACKET, req, req_len));
    wait_result(&line, resp, &len);
    CHECK_EQ(line, RDM_LINE_TIMEOUT);
    CHECK_EQ(len, 0);
    uint64_t waited = now - fake[0].end_us;   // since the request ended
    CHECK(waited >= RDM_REPLY_WAIT_US && waited < RDM_REPLY_WAIT_US + 200);
    int frames = fake[0].starts;
    run_us(1000);
    CHECK_EQ(fake[0].starts, frames + 1);     // DMX is back within a millisecond
}

static void rdm_broadcast_gets_no_listening(void) {
    uint8_t req[RDM_MAX_PACKET], resp[RDM_MAX_PACKET];
    enum rdm_line line;
    size_t len;
    sending_port();
    size_t req_len = get_request(req, RDM_UID_BROADCAST_ALL);
    fake[0].reply_len = 5;   // would be read if the port listened
    CHECK(dmx_output_rdm_request(&port[0], RDM_EXPECT_NOTHING, req, req_len));
    wait_result(&line, resp, &len);
    CHECK_EQ(line, RDM_LINE_TIMEOUT);
    CHECK_EQ(fake[0].line, DMX_LINE_DRIVEN);
    CHECK_EQ(fake[0].reply_read, 0);
}

static void rdm_noise_before_the_answer(void) {
    uint8_t req[RDM_MAX_PACKET], resp[RDM_MAX_PACKET], answer[RDM_MAX_PACKET];
    enum rdm_line line;
    size_t len;
    sending_port();
    size_t req_len = get_request(req, DEVICE), answer_len = get_answer(answer);
    fake[0].reply[0] = 0x00;
    fake[0].reply[1] = 0xFE;
    memcpy(fake[0].reply + 2, answer, answer_len);
    fake[0].reply_len = answer_len + 2;
    CHECK(dmx_output_rdm_request(&port[0], RDM_EXPECT_PACKET, req, req_len));
    wait_result(&line, resp, &len);
    CHECK_EQ(line, RDM_LINE_RESPONSE);
    CHECK_EQ(len, answer_len);
    CHECK(memcmp(resp, answer, len) == 0);
}

static void rdm_break_alone_is_a_collision(void) {
    uint8_t req[RDM_MAX_PACKET], resp[RDM_MAX_PACKET];
    enum rdm_line line;
    size_t len;
    sending_port();
    size_t req_len = get_request(req, DEVICE);
    fake[0].reply_len = 1;      // never delivered: only the line error is
    fake[0].reply_break = true;
    fake[0].reply_delay_us = 1000;
    CHECK(dmx_output_rdm_request(&port[0], RDM_EXPECT_PACKET, req, req_len));
    fake[0].reply_read = 1;
    uint64_t from = now;
    while (!dmx_output_rdm_result(&port[0], &line, resp, sizeof resp, &len) && now - from < 100000) {
        run_us(7);
        fake[0].reply_read = 1;
    }
    CHECK_EQ(line, RDM_LINE_COLLISION);
}

static void rdm_slow_device_with_a_longer_wait(void) {
    uint8_t req[RDM_MAX_PACKET], resp[RDM_MAX_PACKET];
    enum rdm_line line;
    size_t len;
    sending_port();
    size_t req_len = get_request(req, DEVICE);
    fake[0].reply_len = get_answer(fake[0].reply);
    fake[0].reply_delay_us = 60000;

    CHECK(dmx_output_rdm_request(&port[0], RDM_EXPECT_PACKET, req, req_len));
    wait_result(&line, resp, &len);
    CHECK_EQ(line, RDM_LINE_TIMEOUT);          // too late by the standard

    dmx_output_set_rdm_wait(&port[0], 100000);
    CHECK(dmx_output_rdm_request(&port[0], RDM_EXPECT_PACKET, req, req_len));
    uint64_t took = wait_result(&line, resp, &len);
    CHECK_EQ(line, RDM_LINE_RESPONSE);
    CHECK_EQ(len, fake[0].reply_len);
    CHECK(took < 100000);                      // does not wait on once the answer is whole
}

static void rdm_and_power(void) {
    uint8_t req[RDM_MAX_PACKET], resp[RDM_MAX_PACKET];
    enum rdm_line line = RDM_LINE_RESPONSE;
    size_t len;
    begin(HOLD);
    size_t req_len = get_request(req, DEVICE);
    CHECK(!dmx_output_rdm_request(&port[0], RDM_EXPECT_PACKET, req, req_len));   // port off

    // Switched off while listening.
    dmx_output_enable(&port[0], true);
    fill(0, 40);
    run_us(100000);
    dmx_output_set_rdm_wait(&port[0], 500000);
    CHECK(dmx_output_rdm_request(&port[0], RDM_EXPECT_PACKET, req, req_len));
    while (!fake[0].listening) run_us(7);
    dmx_output_enable(&port[0], false);
    run_us(100);
    CHECK(!fake[0].listening && !fake[0].power);
    CHECK(dmx_output_rdm_result(&port[0], &line, resp, sizeof resp, &len));
    CHECK_EQ(line, RDM_LINE_TIMEOUT);

    // A port that has stopped sending levels still does RDM.
    begin(STOP);
    dmx_output_enable(&port[0], true);
    fill(0, 40);
    run_us(100000);
    dmx_output_terminated(&port[0]);
    run_us(100000);
    CHECK_EQ(fake[0].line, DMX_LINE_IDLE);
    int starts = fake[0].starts;
    fake[0].reply_len = get_answer(fake[0].reply);
    CHECK(dmx_output_rdm_request(&port[0], RDM_EXPECT_PACKET, req, req_len));
    wait_result(&line, resp, &len);
    CHECK_EQ(line, RDM_LINE_RESPONSE);
    run_us(10000);
    CHECK_EQ(fake[0].line, DMX_LINE_IDLE);     // let go of again
    CHECK_EQ(fake[0].starts, starts);
}

// Three devices on the line, answering as real ones do.
static struct { rdm_uid uid; bool muted; } devices[3] = {
    {0x7FF000000010ull, false}, {0x7FF000000011ull, false}, {0x1234ABCDEF01ull, false}};

static void respond(struct fake *f) {
    struct rdm_msg m;
    f->reply_len = 0;
    f->reply_break = false;
    f->reply_delay_us = 400;
    if (rdm_decode(f->copy, f->len, &m) != RDM_OK) return;
    if (m.pid == RDM_PID_DISC_UNIQUE_BRANCH) {
        rdm_uid lower = 0, upper = 0;
        for (int i = 0; i < 6; i++) {
            lower = lower << 8 | m.pd[i];
            upper = upper << 8 | m.pd[6 + i];
        }
        uint8_t one[RDM_DUB_RESPONSE_SIZE];
        memset(f->reply, 0, sizeof one);
        for (int i = 0; i < 3; i++) {
            if (devices[i].muted || devices[i].uid < lower || devices[i].uid > upper) continue;
            rdm_dub_encode(devices[i].uid, one);
            for (size_t j = 0; j < sizeof one; j++) f->reply[j] |= one[j];
            f->reply_len = sizeof one;
        }
    } else if (m.pid == RDM_PID_DISC_MUTE) {
        for (int i = 0; i < 3; i++) {
            if (devices[i].uid != m.dest) continue;
            devices[i].muted = true;
            struct rdm_msg a = {.dest = m.src, .src = m.dest, .transaction = m.transaction,
                                .port_or_type = RDM_ACK, .cc = RDM_DISCOVERY_COMMAND_RESPONSE,
                                .pid = RDM_PID_DISC_MUTE, .pdl = 2};
            f->reply_len = rdm_encode(&a, f->reply, sizeof f->reply);
            f->reply_break = true;
        }
    }
}

static enum rdm_line transact(void *ctx, enum rdm_expect expect, const uint8_t *req,
                              size_t req_len, uint8_t *resp, size_t resp_size, size_t *resp_len) {
    (void)ctx;
    (void)resp_size;
    enum rdm_line line = RDM_LINE_TIMEOUT;
    struct rdm_msg m;
    CHECK(dmx_output_rdm_request(&port[0], expect, req, req_len));
    // Un-mute is a broadcast: nobody answers, but everybody obeys.
    if (rdm_decode(req, req_len, &m) == RDM_OK && m.pid == RDM_PID_DISC_UN_MUTE)
        for (int i = 0; i < 3; i++) devices[i].muted = false;
    wait_result(&line, resp, resp_len);
    return line;
}

static void rdm_discovery_through_a_port(void) {
    static struct rdm_discovery d;
    rdm_uid found[8];
    sending_port();
    fake[0].responder = respond;
    for (int i = 0; i < 3; i++) devices[i].muted = true;
    int frames = fake[0].starts;
    uint64_t from = now;

    rdm_discovery_start(&d, SRC, 1, found, 8);
    while (rdm_discovery_step(&d, transact, NULL) == RDM_DISC_RUNNING) {}
    CHECK_EQ(d.status, RDM_DISC_COMPLETE);
    CHECK_EQ(d.count, 3);
    for (int i = 0; i < 3; i++) {
        bool there = false;
        for (size_t j = 0; j < d.count; j++) there |= found[j] == devices[i].uid;
        CHECK(there);
    }
    // DMX kept at least half its usual rate meanwhile.
    CHECK((uint64_t)(fake[0].starts - frames) * frame_us() * 2 >= now - from);
    CHECK_EQ(fake[0].copy[0] == RDM_SC ? 40 : fake[0].copy[1], 40);
}

int main(void) {
    RUN(off_until_enabled);
    RUN(dark_until_data);
    RUN(five_ports_at_full_rate);
    RUN(new_levels_go_out_in_the_next_frame);
    RUN(rejected_data_changes_nothing);
    RUN(signal_loss);
    RUN(stop_and_start_again);
    RUN(setting_changed_while_running);
    RUN(switched_off_at_any_moment);
    RUN(old_data_is_not_shown_as_new);
    RUN(stuck_frame_is_retried);
    RUN(rdm_request_and_answer);
    RUN(rdm_no_answer);
    RUN(rdm_broadcast_gets_no_listening);
    RUN(rdm_noise_before_the_answer);
    RUN(rdm_break_alone_is_a_collision);
    RUN(rdm_slow_device_with_a_longer_wait);
    RUN(rdm_and_power);
    RUN(rdm_discovery_through_a_port);
    return TEST_RESULT();
}
