// DMX512 frame model: one universe of data per port, and the line timing.
#ifndef DMX_H
#define DMX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DMX_NUM_PORTS  5
#define DMX_SLOTS      512
#define DMX_FRAME_SIZE (1 + DMX_SLOTS)   // start code + slots

#define DMX_START_CODE_NULL 0x00         // ordinary dimmer data
#define DMX_START_CODE_RDM  0xCC

// 250 kbaud: 4 us per bit; 11 bits per slot (start, 8 data, 2 stop).
#define DMX_BAUD    250000u
#define DMX_SLOT_US (11u * 1000000u / DMX_BAUD)

// Minimums from docs/spec.md.
#define DMX_SPEC_MIN_BREAK_US 92u
#define DMX_SPEC_MIN_MAB_US   12u

// E1.20 tables 3-1 and 3-2 set tighter limits for every packet an RDM
// controller sends, ordinary DMX included. We are one, so these apply.
#define DMX_MIN_BREAK_US 176u
#define DMX_MAX_BREAK_US 352u
#define DMX_MIN_MAB_US   12u
#define DMX_MAX_MAB_US   88u
#define DMX_MIN_GAP_US   176u   // end of one packet to start of the next

struct dmx_timing {
    uint32_t break_us;
    uint32_t mab_us;   // mark after break
    uint32_t gap_us;   // idle time after the last slot
};

// The timing we use, set by app/dmx_out.pio: just above the shortest break and
// mark that E1.20 allows.
#define DMX_TIMING_DEFAULT \
    ((struct dmx_timing){180, 16, DMX_MIN_GAP_US})

bool dmx_timing_valid(const struct dmx_timing *t);

// Break + mark-after-break + start code + slots, in microseconds.
// slots above 512 count as 512.
uint32_t dmx_frame_us(const struct dmx_timing *t, size_t slots);

// Refresh rate in millihertz (44000 = 44 Hz), counting the gap too.
uint32_t dmx_refresh_mhz(const struct dmx_timing *t, size_t slots);

// The data for one port, in the order it goes out on the line.
// frame[0] is the start code, frame[n] is DMX channel n.
struct dmx_universe {
    uint8_t frame[DMX_FRAME_SIZE];
};

// Null start code, all channels 0.
void dmx_universe_clear(struct dmx_universe *u);

// Replaces the whole universe. Channels beyond len become 0, so nothing stale
// stays on the output. Only the null start code is accepted: fixtures would
// take other data for light levels. Returns false, changing nothing, if the
// start code or the length is wrong.
bool dmx_universe_load(struct dmx_universe *u, uint8_t start_code,
                       const uint8_t *slots, size_t len);

#endif
