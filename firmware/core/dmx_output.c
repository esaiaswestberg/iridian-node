#include "dmx_output.h"

void dmx_output_init(struct dmx_output *o, const struct dmx_hw *hw, int port,
                     struct signal_loss_config config) {
    *o = (struct dmx_output){.hw = hw, .port = port, .state = DMX_OFF};
    atomic_init(&o->enabled, false);
    signal_loss_init(&o->loss, config);
}

void dmx_output_enable(struct dmx_output *o, bool on) {
    atomic_store(&o->enabled, on);
}

bool dmx_output_write(struct dmx_output *o, uint8_t start_code, const uint8_t *slots,
                      size_t len, uint32_t now_ms) {
    o->hw->lock();
    bool ok = dmx_universe_load(&o->shared.data, start_code, slots, len);
    if (ok) {
        o->shared.data_ms = now_ms;
        o->shared.fresh = true;
        o->shared.terminated = false;
    }
    o->hw->unlock();
    return ok;
}

void dmx_output_terminated(struct dmx_output *o) {
    o->hw->lock();
    o->shared.terminated = true;
    o->hw->unlock();
}

void dmx_output_set_config(struct dmx_output *o, struct signal_loss_config config) {
    o->hw->lock();
    o->shared.config = config;
    o->shared.new_config = true;
    o->hw->unlock();
}

struct dmx_output_status dmx_output_status(struct dmx_output *o) {
    o->hw->lock();
    struct dmx_output_status s = o->shared.status;
    o->hw->unlock();
    return s;
}

// Takes in what the host link left, and tells it how the port is doing.
static void exchange(struct dmx_output *o, uint32_t now_ms) {
    o->hw->lock();
    if (o->shared.new_config) {
        signal_loss_set_config(&o->loss, o->shared.config, now_ms);
        o->shared.new_config = false;
    }
    if (o->shared.fresh) {
        o->latest = o->shared.data;
        // Stamped when it arrived: the port may have been off since then.
        signal_loss_frame(&o->loss, o->shared.data_ms);
        o->shared.fresh = false;
    }
    if (o->shared.terminated) {
        signal_loss_terminated(&o->loss, now_ms);
        o->shared.terminated = false;
    }
    signal_loss_update(&o->loss, now_ms);
    o->shared.status = (struct dmx_output_status){
        .powered = o->state != DMX_OFF,
        .sending = o->state >= DMX_GAP && signal_loss_sending(&o->loss),
        .signal = o->loss.state,
        .frames = o->frames,
        .stalls = o->stalls,
    };
    o->hw->unlock();
}

static void enter(struct dmx_output *o, enum dmx_output_state state, uint64_t now_us,
                  uint32_t wait_us) {
    o->state = state;
    o->since_us = now_us;
    o->wait_us = wait_us;
}

static void set_line(struct dmx_output *o, enum dmx_line line) {
    o->hw->line(o->port, line);
    o->driven = line == DMX_LINE_DRIVEN;
}

static void next_frame(struct dmx_output *o, uint64_t now_us) {
    const uint32_t gap_us = DMX_TIMING_DEFAULT.gap_us;

    exchange(o, (uint32_t)(now_us / 1000));
    if (!signal_loss_sending(&o->loss)) {
        if (o->driven) set_line(o, DMX_LINE_IDLE);
        enter(o, DMX_GAP, now_us, DMX_IDLE_CHECK_US);
    } else if (!o->driven) {
        set_line(o, DMX_LINE_DRIVEN);
        enter(o, DMX_GAP, now_us, gap_us);
    } else {
        signal_loss_apply(&o->loss, &o->latest, &o->out);
        o->hw->start(o->port, o->out.frame, DMX_FRAME_SIZE);
        enter(o, DMX_SENDING, now_us, DMX_STALL_US);
    }
}

void dmx_output_poll(struct dmx_output *o, uint64_t now_us) {
    const uint32_t gap_us = DMX_TIMING_DEFAULT.gap_us;
    bool waited = now_us - o->since_us >= o->wait_us;

    if (!atomic_load(&o->enabled)) {
        if (o->state != DMX_OFF) {
            // Let go of the transceiver before it loses power. This does not
            // wait for the frame to end: the supply may be overloaded.
            set_line(o, DMX_LINE_RELEASED);
            o->hw->power(o->port, false);
            enter(o, DMX_OFF, now_us, 0);
            exchange(o, (uint32_t)(now_us / 1000));
        }
        return;
    }

    switch (o->state) {
    case DMX_OFF:
        o->hw->power(o->port, true);
        enter(o, DMX_SETTLING, now_us, DMX_SETTLE_US);
        break;
    case DMX_SETTLING:
        if (!waited) break;
        set_line(o, DMX_LINE_IDLE);
        enter(o, DMX_GAP, now_us, gap_us);
        break;
    case DMX_SENDING:
        if (!o->hw->busy(o->port)) {
            o->frames++;
        } else if (waited) {
            o->stalls++;
            set_line(o, DMX_LINE_IDLE);
        } else {
            break;
        }
        enter(o, DMX_GAP, now_us, gap_us);
        break;
    case DMX_GAP:
        if (waited) next_frame(o, now_us);
        break;
    }
}
