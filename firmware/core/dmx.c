#include "dmx.h"

#include <string.h>

bool dmx_timing_valid(const struct dmx_timing *t) {
    return t->break_us >= DMX_MIN_BREAK_US && t->break_us <= DMX_MAX_BREAK_US &&
           t->mab_us >= DMX_MIN_MAB_US && t->mab_us <= DMX_MAX_MAB_US &&
           t->gap_us >= DMX_MIN_GAP_US;
}

uint32_t dmx_frame_us(const struct dmx_timing *t, size_t slots) {
    if (slots > DMX_SLOTS) slots = DMX_SLOTS;
    return t->break_us + t->mab_us + (uint32_t)(slots + 1) * DMX_SLOT_US;
}

uint32_t dmx_refresh_mhz(const struct dmx_timing *t, size_t slots) {
    return 1000000000u / (dmx_frame_us(t, slots) + t->gap_us);
}

void dmx_universe_clear(struct dmx_universe *u) {
    memset(u->frame, 0, sizeof u->frame);
}

bool dmx_universe_load(struct dmx_universe *u, uint8_t start_code,
                       const uint8_t *slots, size_t len) {
    if (start_code != DMX_START_CODE_NULL || len > DMX_SLOTS) return false;
    u->frame[0] = start_code;
    if (len > 0) memcpy(u->frame + 1, slots, len);
    memset(u->frame + 1 + len, 0, DMX_SLOTS - len);
    return true;
}
