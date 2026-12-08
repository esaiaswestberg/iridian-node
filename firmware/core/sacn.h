// sACN (ANSI E1.31) data packets: parsing.
//
// Checked against ANSI E1.31-2025.
#ifndef SACN_H
#define SACN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SACN_UDP_PORT         5568
#define SACN_MIN_UNIVERSE     1
#define SACN_MAX_UNIVERSE     63999
#define SACN_MAX_PRIORITY     200
#define SACN_HEADER_SIZE      126   // up to and including the DMX start code
#define SACN_MAX_PACKET       (SACN_HEADER_SIZE + 512)
#define SACN_CID_SIZE         16
#define SACN_SOURCE_NAME_SIZE 64

// A source silent for this long is lost. Use it as the signal-loss timeout on
// a port fed by sACN (Art-Net needs a longer one).
#define SACN_LOSS_TIMEOUT_MS  2500u

enum sacn_result {
    SACN_OK,
    SACN_ERR_NOT_SACN,   // not an sACN packet at all
    SACN_ERR_NOT_DATA,   // sACN, but not light levels (sync or discovery)
    SACN_ERR_SHORT,      // fewer bytes than the packet needs
    SACN_ERR_LENGTH,     // the length fields disagree
    SACN_ERR_FIELD,      // a field has a value that is not allowed
};

struct sacn_data {
    uint8_t cid[SACN_CID_SIZE];              // identifies the sender
    char source_name[SACN_SOURCE_NAME_SIZE];
    uint8_t priority;                        // 0-200; higher wins
    uint16_t sync_address;
    uint8_t sequence;
    bool preview;        // for visualisers: do not put on the output
    bool terminated;     // the sender is stopping; ignore the levels
    bool force_sync;
    uint16_t universe;
    uint8_t start_code;  // 0 = light levels
    uint16_t slot_count; // 0 to 512
    const uint8_t *slots;   // points into the packet
};

enum sacn_result sacn_parse_data(const uint8_t *buf, size_t len, struct sacn_data *d);

// False for a repeated packet or one that arrived late (0 to 19 behind).
// Compare only packets from the same sender and universe.
bool sacn_sequence_ok(uint8_t last, uint8_t sequence);

// The multicast address for a universe: 239.255.hi.lo. False if out of range.
bool sacn_multicast_ip(uint16_t universe, uint8_t ip[4]);

#endif
