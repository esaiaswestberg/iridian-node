// What a port does when its source goes silent: hold the last frame (default),
// fade to blackout, or stop sending DMX. One of these per port. Time is a free-running
// millisecond counter passed in by the caller; it may wrap around.
#ifndef SIGNAL_LOSS_H
#define SIGNAL_LOSS_H

#include <stdbool.h>
#include <stdint.h>

#include "dmx.h"

// The spec gives no times, so these are our choice. 10 s because Art-Net lets
// a source repeat unchanged data as seldom as every 4 s. For sACN, use
// SACN_LOSS_TIMEOUT_MS instead.
#define SIGNAL_LOSS_DEFAULT_TIMEOUT_MS 10000u
#define SIGNAL_LOSS_DEFAULT_FADE_MS    2000u

enum signal_loss_mode {
    SIGNAL_LOSS_HOLD,
    SIGNAL_LOSS_FADE,
    SIGNAL_LOSS_STOP,  // required by E1.31 section 10.2.2
};

enum signal_state {
    SIGNAL_NONE,       // nothing received since start-up: output is 0
    SIGNAL_LIVE,
    SIGNAL_HOLDING,    // lost, last frame still on the output
    SIGNAL_FADING,
    SIGNAL_BLACKOUT,
    SIGNAL_STOPPED,    // lost, no DMX frames sent
};

struct signal_loss_config {
    enum signal_loss_mode mode;
    uint32_t timeout_ms;   // silence for this long counts as lost
    uint32_t fade_ms;      // 0 = straight to blackout
};

#define SIGNAL_LOSS_CONFIG_DEFAULT \
    ((struct signal_loss_config){SIGNAL_LOSS_HOLD, SIGNAL_LOSS_DEFAULT_TIMEOUT_MS, \
                                 SIGNAL_LOSS_DEFAULT_FADE_MS})

struct signal_loss {
    struct signal_loss_config config;
    enum signal_state state;
    uint32_t last_frame_ms;
    uint32_t fade_start_ms;
    uint8_t level;         // 255 = full, 0 = blackout
};

void signal_loss_init(struct signal_loss *s, struct signal_loss_config config);

// Changes the setting while running. Switching to fade while holding starts
// the fade. Switching to hold never brings faded lights back up; they stay
// where they are until data returns. Switching to stop while lost stops at
// once, and a stopped port stays stopped until data returns.
void signal_loss_set_config(struct signal_loss *s, struct signal_loss_config config,
                            uint32_t now_ms);

// Call for every valid frame from the source.
void signal_loss_frame(struct signal_loss *s, uint32_t now_ms);

// Call when the source says it is stopping (sACN stream terminated).
void signal_loss_terminated(struct signal_loss *s, uint32_t now_ms);

// Call at least once per DMX frame. Returns the output level, 0 to 255.
uint8_t signal_loss_update(struct signal_loss *s, uint32_t now_ms);

// False when the port must not send DMX frames. RDM may still use the line.
bool signal_loss_sending(const struct signal_loss *s);

// Writes the frame to send: in, scaled by the current level. in and out may be
// the same only if in is not needed again, since a fade always scales the
// original frame.
void signal_loss_apply(const struct signal_loss *s, const struct dmx_universe *in,
                       struct dmx_universe *out);

#endif
