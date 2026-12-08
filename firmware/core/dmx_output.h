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
#include "signal_loss.h"

// From switching a port's supply on to using its transceiver. The power switch
// rises in about 1 ms; the rest is margin for the isolated supply.
#define DMX_SETTLE_US 20000u

// A full frame takes 23 ms. One that takes this long has got stuck.
#define DMX_STALL_US 50000u

// How often a port that is not sending looks for new data.
#define DMX_IDLE_CHECK_US 1000u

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
    // Keeps the two cores apart. Held only for a short copy.
    void (*lock)(void);
    void (*unlock)(void);
};

enum dmx_output_state {
    DMX_OFF,
    DMX_SETTLING,
    DMX_GAP,       // between frames, or not sending
    DMX_SENDING,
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

// --- Called by the output core ---

// Does whatever is due now. Never waits.
void dmx_output_poll(struct dmx_output *o, uint64_t now_us);

#endif
