#include "dmx_output.h"

#include <string.h>

void dmx_output_init(struct dmx_output *o, const struct dmx_hw *hw, int port,
                     struct signal_loss_config config) {
    *o = (struct dmx_output){.hw = hw, .port = port, .state = DMX_OFF};
    atomic_init(&o->enabled, false);
    signal_loss_init(&o->loss, config);
    o->shared.reply_wait_us = RDM_REPLY_WAIT_US;
}

bool dmx_output_rdm_request(struct dmx_output *o, enum rdm_expect expect,
                            const uint8_t *req, size_t len) {
    if (len == 0 || len > RDM_MAX_PACKET) return false;
    o->hw->lock();
    bool ok = o->shared.rdm == DMX_RDM_FREE && o->shared.status.powered;
    if (ok) {
        memcpy(o->shared.req, req, len);
        o->shared.req_len = len;
        o->shared.expect = expect;
        o->shared.rdm = DMX_RDM_QUEUED;
    }
    o->hw->unlock();
    return ok;
}

bool dmx_output_rdm_result(struct dmx_output *o, enum rdm_line *line,
                           uint8_t *resp, size_t size, size_t *len) {
    o->hw->lock();
    bool done = o->shared.rdm == DMX_RDM_DONE;
    if (done) {
        *line = o->shared.result;
        *len = o->shared.resp_len < size ? o->shared.resp_len : size;
        memcpy(resp, o->shared.resp, *len);
        o->shared.rdm = DMX_RDM_FREE;
    }
    o->hw->unlock();
    return done;
}

void dmx_output_set_rdm_wait(struct dmx_output *o, uint32_t us) {
    o->hw->lock();
    o->shared.reply_wait_us = us < RDM_REPLY_WAIT_US ? RDM_REPLY_WAIT_US : us;
    o->hw->unlock();
}

// Takes a queued request over to the output core. False if there is none.
static bool rdm_take(struct dmx_output *o) {
    o->hw->lock();
    bool queued = o->shared.rdm == DMX_RDM_QUEUED;
    if (queued) {
        memcpy(o->req, o->shared.req, o->shared.req_len);
        o->req_len = o->shared.req_len;
        o->expect = o->shared.expect;
        o->reply_wait_us = o->shared.reply_wait_us;
        o->shared.rdm = DMX_RDM_ACTIVE;
    }
    o->hw->unlock();
    return queued;
}

static bool rdm_queued(struct dmx_output *o) {
    o->hw->lock();
    bool queued = o->shared.rdm == DMX_RDM_QUEUED;
    o->hw->unlock();
    return queued;
}

// Hands the outcome back. An answer is passed on from its start code; what
// came before that is noise from the line changing direction.
static void rdm_finish(struct dmx_output *o, enum rdm_line result) {
    const uint8_t *resp = o->resp;
    size_t len = o->resp_len;
    if (result == RDM_LINE_RESPONSE && o->expect == RDM_EXPECT_PACKET) {
        const uint8_t *sc = memchr(resp, RDM_SC, len);
        if (sc) {
            len -= (size_t)(sc - resp);
            resp = sc;
        }
    }
    if (len > RDM_MAX_PACKET) len = RDM_MAX_PACKET;
    o->hw->lock();
    if (o->shared.rdm == DMX_RDM_ACTIVE) {
        o->shared.result = result;
        o->shared.resp_len = result == RDM_LINE_RESPONSE ? len : 0;
        memcpy(o->shared.resp, resp, o->shared.resp_len);
        o->shared.rdm = DMX_RDM_DONE;
    }
    o->hw->unlock();
}

// Whether the bytes so far hold a whole answer, so that listening can stop
// before the line has been quiet for long.
static bool rdm_answer_complete(const struct dmx_output *o) {
    if (o->expect == RDM_EXPECT_DUB) return o->resp_len >= RDM_DUB_RESPONSE_SIZE;
    const uint8_t *sc = memchr(o->resp, RDM_SC, o->resp_len);
    if (!sc) return o->resp_len >= sizeof o->resp;
    size_t have = o->resp_len - (size_t)(sc - o->resp);
    return have >= 3 && have >= (size_t)sc[2] + 2;   // message length + checksum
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
    // An RDM request goes out between two DMX frames, never two in a row
    // while there is DMX to send.
    bool rdm = rdm_queued(o) && !(o->rdm_last && signal_loss_sending(&o->loss));
    if (rdm && !o->driven) {
        set_line(o, DMX_LINE_DRIVEN);
        enter(o, DMX_GAP, now_us, gap_us);
    } else if (rdm && rdm_take(o)) {
        o->rdm_last = true;
        o->hw->start(o->port, o->req, o->req_len);
        enter(o, DMX_RDM_SENDING, now_us, DMX_STALL_US);
    } else if (!signal_loss_sending(&o->loss)) {
        o->rdm_last = false;
        if (o->driven) set_line(o, DMX_LINE_IDLE);
        enter(o, DMX_GAP, now_us, DMX_IDLE_CHECK_US);
    } else if (!o->driven) {
        set_line(o, DMX_LINE_DRIVEN);
        enter(o, DMX_GAP, now_us, gap_us);
    } else {
        o->rdm_last = false;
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
            if (o->state == DMX_RDM_LISTENING) o->hw->rx_end(o->port);
            if (o->state == DMX_RDM_SENDING || o->state == DMX_RDM_LISTENING)
                rdm_finish(o, RDM_LINE_TIMEOUT);
            set_line(o, DMX_LINE_RELEASED);
            o->hw->power(o->port, false);
            enter(o, DMX_OFF, now_us, 0);
            o->hw->lock();
            if (o->shared.rdm == DMX_RDM_QUEUED) {   // it will never go out
                o->shared.result = RDM_LINE_TIMEOUT;
                o->shared.resp_len = 0;
                o->shared.rdm = DMX_RDM_DONE;
            }
            o->hw->unlock();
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
    case DMX_RDM_SENDING:
        if (o->hw->busy(o->port)) {
            if (!waited) break;
            o->stalls++;
            set_line(o, DMX_LINE_IDLE);
            rdm_finish(o, RDM_LINE_TIMEOUT);
            enter(o, DMX_GAP, now_us, gap_us);
        } else if (o->expect == RDM_EXPECT_NOTHING) {
            rdm_finish(o, RDM_LINE_TIMEOUT);
            enter(o, DMX_GAP, now_us, gap_us);
        } else {
            // Let go of the line at once: the answer may start 176 us from now.
            set_line(o, DMX_LINE_IDLE);
            o->hw->rx_begin(o->port);
            o->resp_len = 0;
            o->resp_bad = false;
            o->heard_us = 0;
            enter(o, DMX_RDM_LISTENING, now_us, o->reply_wait_us);
        }
        break;
    case DMX_RDM_LISTENING: {
        bool bad = false;
        size_t n = o->hw->rx_read(o->port, o->resp + o->resp_len,
                                  sizeof o->resp - o->resp_len, &bad);
        o->resp_len += n;
        o->resp_bad |= bad;
        if (n || bad) o->heard_us = now_us;
        // With a longer wait (a slow, simulated device) bytes may be as far apart.
        uint32_t quiet_us = o->reply_wait_us > RDM_REPLY_WAIT_US ? o->reply_wait_us
                                                                 : RDM_BYTE_GAP_US;
        bool over = o->heard_us ? now_us - o->heard_us >= quiet_us : waited;
        if (!over && !rdm_answer_complete(o) &&
            now_us - o->since_us < RDM_ANSWER_MAX_US + o->reply_wait_us)
            break;
        o->hw->rx_end(o->port);
        rdm_finish(o, o->resp_len ? RDM_LINE_RESPONSE
                      : o->resp_bad ? RDM_LINE_COLLISION : RDM_LINE_TIMEOUT);
        uint32_t spent = (uint32_t)(now_us - o->since_us);
        uint32_t need = o->expect == RDM_EXPECT_DUB ? RDM_DISCOVERY_GAP_US : gap_us;
        enter(o, DMX_GAP, now_us, spent >= need ? gap_us : need - spent < gap_us ? gap_us : need - spent);
        break;
    }
    }
}
