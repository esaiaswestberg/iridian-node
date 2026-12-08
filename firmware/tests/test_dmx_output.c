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
} fake[DMX_NUM_PORTS];
static uint64_t now;
static int lock_depth;

static uint32_t frame_us(void) {
    struct dmx_timing t = DMX_TIMING_DEFAULT;
    return dmx_frame_us(&t, DMX_SLOTS);
}

static void finish(struct fake *f) {
    if (f->sending && !f->stuck && now >= f->start_us + frame_us()) {
        f->sending = false;
        f->end_us = f->start_us + frame_us();
        CHECK(memcmp(f->frame, f->copy, sizeof f->copy) == 0);   // unchanged meanwhile
    }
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
    CHECK(now - f->end_us >= DMX_MIN_GAP_US);
    CHECK_EQ(len, DMX_FRAME_SIZE);
    memcpy(f->copy, frame, len);
    f->frame = frame;
    f->start_us = now;
    f->sending = true;
    f->starts++;
}

static bool fake_busy(int p) {
    finish(&fake[p]);
    return fake[p].sending;
}

static void fake_lock(void) { CHECK_EQ(lock_depth++, 0); }
static void fake_unlock(void) { CHECK_EQ(--lock_depth, 0); }

static const struct dmx_hw hw = {fake_power, fake_line, fake_start, fake_busy,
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
    return TEST_RESULT();
}
