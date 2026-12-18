// Live DMX output of one port: switches the port's supply on, then sends frame
// after frame for as long as the port is enabled. Plain logic; the hardware is
// reached through struct dmx_hw.
//
// Two processor cores use this. One (the host link) calls enable, write,
// terminated, set_config and status. The other calls poll, over and over, and
// is the only one that touches the hardware.
#ifndef DMX_OUTPUT_H
#define DMX_OUTPUT_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dmx.h"
#include "rdm_discovery.h"
#include "signal_loss.h"

// From switching a port's supply on to using its transceiver. The power switch
// rises in about 1 ms; the rest is margin for the isolated supply.
#define DMX_SETTLE_US 20000u

// A full frame takes 23 ms. One that takes this long has got stuck.
#define DMX_STALL_US 50000u

// How often a port that is not sending looks for new data.
#define DMX_IDLE_CHECK_US 1000u

// RDM (E1.20 table 3-2). A device must start its answer within 2 ms; we wait a
// little longer. Within an answer, bytes may be up to 2 ms apart.
#define RDM_REPLY_WAIT_US  2800u
#define RDM_BYTE_GAP_US    2100u
// After a discovery request, before the next packet of any kind.
#define RDM_DISCOVERY_GAP_US 5800u
// However slow or noisy the line, an answer ends here.
#define RDM_ANSWER_MAX_US  100000u

enum dmx_line {
    DMX_LINE_RELEASED,   // nothing driven: the transceiver may be unpowered
    DMX_LINE_IDLE,       // ready, but the line is not driven (receiving)
    DMX_LINE_DRIVEN,     // the line is driven, resting at idle between frames
};

struct dmx_hw {
    void (*power)(int port, bool on);
    // RELEASED and IDLE also abandon a frame being sent.
    void (*line)(int port, enum dmx_line state);
    // Starts sending a frame and returns at once. frame stays unchanged until
    // the frame is done or abandoned.
    void (*start)(int port, const uint8_t *frame, size_t len);
    bool (*busy)(int port);
    // RDM: listen on the line (it must be IDLE), collect what has arrived, stop
    // listening. rx_read returns the number of bytes put into buf, and sets
    // *bad if anything arrived that was not a readable byte (a break counts).
    void (*rx_begin)(int port);
    size_t (*rx_read)(int port, uint8_t *buf, size_t size, bool *bad);
    void (*rx_end)(int port);
    // Keeps the two cores apart. Held only for a short copy.
    void (*lock)(void);
    void (*unlock)(void);
};

enum dmx_output_state {
    DMX_OFF,
    DMX_SETTLING,
    DMX_GAP,       // between frames, or not sending
    DMX_SENDING,
    DMX_RDM_SENDING,
    DMX_RDM_LISTENING,
};

enum dmx_rdm_state {
    DMX_RDM_FREE,      // no request
    DMX_RDM_QUEUED,    // waiting for the gap after the current frame
    DMX_RDM_ACTIVE,    // on the line
    DMX_RDM_DONE,      // the result is ready to be collected
};

struct dmx_output_status {
    bool powered;
    bool sending;               // false if off, or stopped by signal loss
    enum signal_state signal;
    uint32_t frames;            // sent since start-up
    uint32_t stalls;            // frames that got stuck
};

struct dmx_output {
    const struct dmx_hw *hw;
    int port;
    atomic_bool enabled;

    // Shared between the cores: only touched with the lock held.
    struct {
        struct dmx_universe data;
        uint32_t data_ms;
        bool fresh;
        bool terminated;
        bool new_config;
        struct signal_loss_config config;
        struct dmx_output_status status;
        // One RDM request at a time.
        enum dmx_rdm_state rdm;
        enum rdm_expect expect;
        uint8_t req[RDM_MAX_PACKET];
        size_t req_len;
        uint8_t resp[RDM_MAX_PACKET];
        size_t resp_len;
        enum rdm_line result;
        uint32_t reply_wait_us;
    } shared;

    // Only touched by poll.
    enum dmx_output_state state;
    uint64_t since_us;          // when the current wait or frame started
    uint32_t wait_us;
    bool driven;
    uint32_t frames, stalls;
    struct signal_loss loss;
    struct dmx_universe latest; // as received
    struct dmx_universe out;    // as sent: scaled by signal loss
    // The RDM request on the line.
    enum rdm_expect expect;
    uint8_t req[RDM_MAX_PACKET];
    size_t req_len;
    uint8_t resp[RDM_MAX_PACKET + 8];   // room for noise before the packet
    size_t resp_len;
    bool resp_bad;
    uint32_t reply_wait_us;
    uint64_t heard_us;          // when the latest byte arrived
    bool rdm_last;              // the last packet was RDM: a DMX frame is due
};

// The port starts off.
void dmx_output_init(struct dmx_output *o, const struct dmx_hw *hw, int port,
                     struct signal_loss_config config);

// --- Called by the host link ---

void dmx_output_enable(struct dmx_output *o, bool on);

// New levels. Same rules and result as dmx_universe_load.
bool dmx_output_write(struct dmx_output *o, uint8_t start_code, const uint8_t *slots,
                      size_t len, uint32_t now_ms);

// The source says it is stopping.
void dmx_output_terminated(struct dmx_output *o);

void dmx_output_set_config(struct dmx_output *o, struct signal_loss_config config);

struct dmx_output_status dmx_output_status(struct dmx_output *o);

// Sends one RDM request between two DMX frames and collects the answer.
// Returns false if the port is off or another request is under way.
bool dmx_output_rdm_request(struct dmx_output *o, enum rdm_expect expect,
                            const uint8_t *req, size_t len);

// False while the request is under way. Otherwise the outcome, as for
// rdm_transact_fn, and the port is free for the next request.
bool dmx_output_rdm_result(struct dmx_output *o, enum rdm_line *line,
                           uint8_t *resp, size_t size, size_t *len);

// How long to wait for an answer to begin. RDM_REPLY_WAIT_US is what the
// standard asks for; a longer time is for testing against a slow, simulated
// device, and also lets the bytes of an answer be that far apart.
void dmx_output_set_rdm_wait(struct dmx_output *o, uint32_t us);

// --- Called by the output core ---

// Does whatever is due now. Never waits.
void dmx_output_poll(struct dmx_output *o, uint64_t now_us);

#endif
