#include "dmx.h"
#include "test.h"

static void timing_meets_spec(void) {
    struct dmx_timing t = DMX_TIMING_DEFAULT;
    CHECK_EQ(DMX_SLOT_US, 44);
    CHECK(t.break_us >= DMX_SPEC_MIN_BREAK_US);
    CHECK(t.mab_us >= DMX_SPEC_MIN_MAB_US);
    CHECK(dmx_timing_valid(&t));
}

static void frame_duration(void) {
    struct dmx_timing t = DMX_TIMING_DEFAULT;
    CHECK_EQ(dmx_frame_us(&t, 512), 176 + 12 + 513 * 44);
    CHECK_EQ(dmx_frame_us(&t, 0), 176 + 12 + 44);
    CHECK_EQ(dmx_frame_us(&t, 1000), dmx_frame_us(&t, 512));
    // The spec's own minimums, for comparison: 44.1 Hz.
    struct dmx_timing spec = {92, 12, 0};
    CHECK_EQ(dmx_frame_us(&spec, 512), 22676);
    CHECK_EQ(dmx_refresh_mhz(&spec, 512), 44099);
}

static void refresh_is_about_44_hz(void) {
    struct dmx_timing t = DMX_TIMING_DEFAULT;
    uint32_t mhz = dmx_refresh_mhz(&t, 512);
    CHECK(mhz >= 43500 && mhz <= 44500);
}

static void timing_limits(void) {
    struct dmx_timing t = DMX_TIMING_DEFAULT;
    t.break_us = 175; CHECK(!dmx_timing_valid(&t));
    t.break_us = 352; CHECK(dmx_timing_valid(&t));
    t.break_us = 353; CHECK(!dmx_timing_valid(&t));
    t = DMX_TIMING_DEFAULT;
    t.mab_us = 11; CHECK(!dmx_timing_valid(&t));
    t.mab_us = 88; CHECK(dmx_timing_valid(&t));
    t.mab_us = 89; CHECK(!dmx_timing_valid(&t));
    t = DMX_TIMING_DEFAULT;
    t.gap_us = 175; CHECK(!dmx_timing_valid(&t));
}

static void load(void) {
    static struct dmx_universe u[DMX_NUM_PORTS];
    uint8_t data[513];
    memset(data, 0xFF, sizeof data);
    memset(u, 0xEE, sizeof u);
    for (int p = 0; p < DMX_NUM_PORTS; p++) dmx_universe_clear(&u[p]);
    for (int i = 0; i < DMX_FRAME_SIZE; i++) CHECK_EQ(u[0].frame[i], 0);

    CHECK(dmx_universe_load(&u[2], DMX_START_CODE_NULL, data, 512));
    CHECK_EQ(u[2].frame[0], 0);
    CHECK_EQ(u[2].frame[1], 0xFF);
    CHECK_EQ(u[2].frame[512], 0xFF);
    CHECK_EQ(u[1].frame[512], 0);   // the neighbours are untouched
    CHECK_EQ(u[3].frame[1], 0);

    // A shorter frame zeroes the rest.
    CHECK(dmx_universe_load(&u[2], DMX_START_CODE_NULL, data, 10));
    CHECK_EQ(u[2].frame[10], 0xFF);
    CHECK_EQ(u[2].frame[11], 0);
    CHECK_EQ(u[2].frame[512], 0);
    CHECK(dmx_universe_load(&u[2], DMX_START_CODE_NULL, NULL, 0));
    CHECK_EQ(u[2].frame[1], 0);
}

static void load_refuses(void) {
    struct dmx_universe u, before;
    uint8_t data[513];
    memset(data, 7, sizeof data);
    CHECK(dmx_universe_load(&u, 0, data, 512));
    before = u;
    memset(data, 9, sizeof data);
    CHECK(!dmx_universe_load(&u, 0, data, 513));
    CHECK(!dmx_universe_load(&u, DMX_START_CODE_RDM, data, 10));
    CHECK(!dmx_universe_load(&u, 0xDD, data, 512));   // sACN per-channel priority
    CHECK(memcmp(&u, &before, sizeof u) == 0);
}

int main(void) {
    RUN(timing_meets_spec);
    RUN(frame_duration);
    RUN(refresh_is_about_44_hz);
    RUN(timing_limits);
    RUN(load);
    RUN(load_refuses);
    return TEST_RESULT();
}
