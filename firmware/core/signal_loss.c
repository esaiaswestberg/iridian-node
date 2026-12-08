#include "signal_loss.h"

// Time since an event. An event stamped slightly in the future (by the other
// core, say) counts as just now.
static uint32_t elapsed(uint32_t now_ms, uint32_t since_ms) {
    uint32_t d = now_ms - since_ms;
    return d > UINT32_MAX / 2 ? 0 : d;
}

static void stop(struct signal_loss *s) {
    s->state = SIGNAL_STOPPED;
    s->level = 0;
}

static void lose(struct signal_loss *s, uint32_t at_ms) {
    s->fade_start_ms = at_ms;
    switch (s->config.mode) {
    case SIGNAL_LOSS_FADE: s->state = SIGNAL_FADING; break;
    case SIGNAL_LOSS_STOP: stop(s); break;
    default:               s->state = SIGNAL_HOLDING; break;
    }
}

void signal_loss_init(struct signal_loss *s, struct signal_loss_config config) {
    *s = (struct signal_loss){.config = config, .state = SIGNAL_NONE};
}

void signal_loss_set_config(struct signal_loss *s, struct signal_loss_config config,
                            uint32_t now_ms) {
    s->config = config;
    bool lost = s->state == SIGNAL_HOLDING || s->state == SIGNAL_FADING ||
                s->state == SIGNAL_BLACKOUT;
    if (lost && config.mode == SIGNAL_LOSS_STOP) {
        stop(s);
    } else if (s->state == SIGNAL_HOLDING && config.mode == SIGNAL_LOSS_FADE) {
        // A fade that was frozen part-way carries on by its old clock, so the
        // lights never jump up.
        if (s->level == 255) s->fade_start_ms = now_ms;
        s->state = SIGNAL_FADING;
    } else if (s->state == SIGNAL_FADING && config.mode == SIGNAL_LOSS_HOLD) {
        s->state = SIGNAL_HOLDING;   // freeze part-way
    }
}

void signal_loss_frame(struct signal_loss *s, uint32_t now_ms) {
    s->state = SIGNAL_LIVE;
    s->last_frame_ms = now_ms;
    s->level = 255;
}

void signal_loss_terminated(struct signal_loss *s, uint32_t now_ms) {
    if (s->state == SIGNAL_LIVE) lose(s, now_ms);
}

uint8_t signal_loss_update(struct signal_loss *s, uint32_t now_ms) {
    if (s->state == SIGNAL_LIVE &&
        elapsed(now_ms, s->last_frame_ms) >= s->config.timeout_ms) {
        // Start the fade from the moment of loss, not from this call.
        lose(s, s->last_frame_ms + s->config.timeout_ms);
    }
    if (s->state == SIGNAL_FADING) {
        uint32_t t = elapsed(now_ms, s->fade_start_ms);
        if (t >= s->config.fade_ms) {
            s->state = SIGNAL_BLACKOUT;
            s->level = 0;
        } else {
            s->level = (uint8_t)(255u - (uint64_t)255u * t / s->config.fade_ms);
        }
    }
    return s->level;
}

bool signal_loss_sending(const struct signal_loss *s) {
    return s->state != SIGNAL_STOPPED;
}

void signal_loss_apply(const struct signal_loss *s, const struct dmx_universe *in,
                       struct dmx_universe *out) {
    out->frame[0] = in->frame[0];
    for (size_t i = 1; i < DMX_FRAME_SIZE; i++)
        out->frame[i] = (uint8_t)(in->frame[i] * s->level / 255);
}
