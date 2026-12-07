#include "signal_loss.h"
#include "test.h"

static const struct signal_loss_config HOLD = {SIGNAL_LOSS_HOLD, 1000, 2000};
static const struct signal_loss_config FADE = {SIGNAL_LOSS_FADE, 1000, 2000};

static void default_is_hold(void) {
    struct signal_loss_config c = SIGNAL_LOSS_CONFIG_DEFAULT;
    CHECK_EQ(c.mode, SIGNAL_LOSS_HOLD);
    CHECK(c.timeout_ms > 4000);   // Art-Net's slowest repeat
}

static void dark_until_first_frame(void) {
    struct signal_loss s;
    signal_loss_init(&s, HOLD);
    CHECK_EQ(signal_loss_update(&s, 0), 0);
    CHECK_EQ(signal_loss_update(&s, 999999), 0);
    CHECK_EQ(s.state, SIGNAL_NONE);
    signal_loss_terminated(&s, 1000000);
    CHECK_EQ(s.state, SIGNAL_NONE);
    signal_loss_frame(&s, 1000000);
    CHECK_EQ(signal_loss_update(&s, 1000000), 255);
    CHECK_EQ(s.state, SIGNAL_LIVE);
}

static void hold(void) {
    struct signal_loss s;
    signal_loss_init(&s, HOLD);
    signal_loss_frame(&s, 100);
    CHECK_EQ(signal_loss_update(&s, 1099), 255);
    CHECK_EQ(s.state, SIGNAL_LIVE);
    CHECK_EQ(signal_loss_update(&s, 1100), 255);
    CHECK_EQ(s.state, SIGNAL_HOLDING);
    CHECK_EQ(signal_loss_update(&s, 100000000), 255);
    signal_loss_frame(&s, 100000001);
    CHECK_EQ(s.state, SIGNAL_LIVE);
}

static void regular_frames_keep_it_live(void) {
    struct signal_loss s;
    signal_loss_init(&s, FADE);
    for (uint32_t t = 0; t < 100000; t += 900) {
        signal_loss_frame(&s, t);
        CHECK_EQ(signal_loss_update(&s, t + 899), 255);
    }
    CHECK_EQ(s.state, SIGNAL_LIVE);
}

static void fade(void) {
    struct signal_loss s;
    signal_loss_init(&s, FADE);
    signal_loss_frame(&s, 0);
    CHECK_EQ(signal_loss_update(&s, 1000), 255);
    CHECK_EQ(s.state, SIGNAL_FADING);
    CHECK_EQ(signal_loss_update(&s, 2000), 128);   // half-way
    uint8_t last = 255;
    for (uint32_t t = 2000; t < 3000; t += 7) {
        uint8_t level = signal_loss_update(&s, t);
        CHECK(level <= last && level > 0);
        last = level;
    }
    CHECK_EQ(signal_loss_update(&s, 3000), 0);
    CHECK_EQ(s.state, SIGNAL_BLACKOUT);
    CHECK_EQ(signal_loss_update(&s, 4000000), 0);
}

static void signal_returns_during_and_after_fade(void) {
    struct signal_loss s;
    signal_loss_init(&s, FADE);
    signal_loss_frame(&s, 0);
    signal_loss_update(&s, 2000);
    CHECK_EQ(s.state, SIGNAL_FADING);
    signal_loss_frame(&s, 2001);
    CHECK_EQ(signal_loss_update(&s, 2001), 255);
    signal_loss_update(&s, 9999);
    CHECK_EQ(s.state, SIGNAL_BLACKOUT);
    signal_loss_frame(&s, 10000);
    CHECK_EQ(signal_loss_update(&s, 10001), 255);
}

static void late_update_fades_from_moment_of_loss(void) {
    struct signal_loss s;
    signal_loss_init(&s, FADE);
    signal_loss_frame(&s, 0);
    CHECK_EQ(signal_loss_update(&s, 2000), 128);
}

static void zero_fade_time(void) {
    struct signal_loss_config c = {SIGNAL_LOSS_FADE, 1000, 0};
    struct signal_loss s;
    signal_loss_init(&s, c);
    signal_loss_frame(&s, 0);
    CHECK_EQ(signal_loss_update(&s, 999), 255);
    CHECK_EQ(signal_loss_update(&s, 1000), 0);
    CHECK_EQ(s.state, SIGNAL_BLACKOUT);
}

static void terminated(void) {
    struct signal_loss s;
    signal_loss_init(&s, FADE);
    signal_loss_frame(&s, 0);
    signal_loss_terminated(&s, 10);
    CHECK_EQ(s.state, SIGNAL_FADING);
    signal_loss_terminated(&s, 500);   // sent three times; must not restart the fade
    CHECK_EQ(signal_loss_update(&s, 1010), 128);

    signal_loss_init(&s, HOLD);
    signal_loss_frame(&s, 0);
    signal_loss_terminated(&s, 10);
    CHECK_EQ(s.state, SIGNAL_HOLDING);
    CHECK_EQ(signal_loss_update(&s, 20), 255);
}

static void clock_wraps(void) {
    struct signal_loss s;
    uint32_t t0 = UINT32_MAX - 500;
    signal_loss_init(&s, FADE);
    signal_loss_frame(&s, t0);
    CHECK_EQ(signal_loss_update(&s, t0 + 999), 255);
    CHECK_EQ(s.state, SIGNAL_LIVE);
    CHECK_EQ(signal_loss_update(&s, t0 + 2000), 128);
    CHECK_EQ(signal_loss_update(&s, t0 + 3000), 0);
}

static void frame_stamped_just_ahead(void) {
    struct signal_loss s;
    signal_loss_init(&s, FADE);
    signal_loss_frame(&s, 5001);
    CHECK_EQ(signal_loss_update(&s, 5000), 255);
    CHECK_EQ(s.state, SIGNAL_LIVE);
}

static void setting_changed_while_lost(void) {
    struct signal_loss s;
    signal_loss_init(&s, HOLD);
    signal_loss_frame(&s, 0);
    signal_loss_update(&s, 50000);
    signal_loss_set_config(&s, FADE, 60000);
    CHECK_EQ(signal_loss_update(&s, 60000), 255);
    CHECK_EQ(signal_loss_update(&s, 61000), 128);
    signal_loss_set_config(&s, HOLD, 61000);
    CHECK_EQ(signal_loss_update(&s, 70000), 128);   // frozen, no jump up
    signal_loss_set_config(&s, FADE, 70000);
    CHECK_EQ(signal_loss_update(&s, 70000), 0);
    signal_loss_set_config(&s, HOLD, 80000);
    CHECK_EQ(signal_loss_update(&s, 80000), 0);
}

static void apply_scales_levels_only(void) {
    struct signal_loss s;
    static struct dmx_universe in, out;
    signal_loss_init(&s, FADE);
    for (int i = 1; i < DMX_FRAME_SIZE; i++) in.frame[i] = (uint8_t)i;
    signal_loss_frame(&s, 0);
    signal_loss_update(&s, 0);
    signal_loss_apply(&s, &in, &out);
    CHECK(memcmp(&in, &out, sizeof in) == 0);
    signal_loss_update(&s, 2000);
    signal_loss_apply(&s, &in, &out);
    CHECK_EQ(out.frame[0], 0);
    CHECK_EQ(out.frame[255], 128);
    CHECK_EQ(out.frame[100], 50);
    CHECK_EQ(in.frame[255], 255);
    signal_loss_update(&s, 3000);
    signal_loss_apply(&s, &in, &out);
    for (int i = 0; i < DMX_FRAME_SIZE; i++) CHECK_EQ(out.frame[i], 0);
}

int main(void) {
    RUN(default_is_hold);
    RUN(dark_until_first_frame);
    RUN(hold);
    RUN(regular_frames_keep_it_live);
    RUN(fade);
    RUN(signal_returns_during_and_after_fade);
    RUN(late_update_fades_from_moment_of_loss);
    RUN(zero_fade_time);
    RUN(terminated);
    RUN(clock_wraps);
    RUN(frame_stamped_just_ahead);
    RUN(setting_changed_while_lost);
    RUN(apply_scales_levels_only);
    return TEST_RESULT();
}
