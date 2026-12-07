// RDM discovery: finds every device on one port by binary search
// (ANSI E1.20-2010 section 7 and appendix E).
//
// It works by asking "is anyone with a number in this range there?". Silence
// means nobody. One clear answer means one device: tell it to keep quiet (mute)
// and ask again. A garbled answer means several talked at once: cut the range
// in half and try each half.
//
// Each step sends one request, so the caller can send DMX frames in between
// and run all five ports in turn.
#ifndef RDM_DISCOVERY_H
#define RDM_DISCOVERY_H

#include "rdm.h"

// What the line does after a request.
enum rdm_expect {
    RDM_EXPECT_NOTHING,   // broadcast: no answer is allowed
    RDM_EXPECT_DUB,       // discovery answer: no break, may collide
    RDM_EXPECT_PACKET,    // normal RDM packet
};

enum rdm_line {
    RDM_LINE_TIMEOUT,     // nothing came back
    RDM_LINE_RESPONSE,    // resp holds the bytes that came back, good or not
    RDM_LINE_COLLISION,   // activity on the line that was not readable bytes
};

// Sends req and waits for the answer. Must keep the E1.20 spacing: after a
// discovery request, at least 5.8 ms before the next packet of any kind
// (table 3-2). *resp_len arrives as 0 and is set with RDM_LINE_RESPONSE.
typedef enum rdm_line (*rdm_transact_fn)(void *ctx, enum rdm_expect expect,
                                         const uint8_t *req, size_t req_len,
                                         uint8_t *resp, size_t resp_size,
                                         size_t *resp_len);

#define RDM_DISC_UN_MUTE_REPEATS 3    // no answer to a broadcast, so repeat it
#define RDM_DISC_BRANCH_ATTEMPTS 3    // E1.20 appendix E
#define RDM_DISC_MUTE_ATTEMPTS   10   // E1.20 appendix E

// Two limits so that a noisy line cannot keep a search going for ever (noise
// looks like a collision everywhere): searches in a row that narrowed down to
// one UID with nobody there, and requests in total.
#define RDM_DISC_MAX_DEAD_ENDS   16
#define RDM_DISC_MAX_REQUESTS    20000

enum rdm_disc_status {
    RDM_DISC_RUNNING,
    RDM_DISC_COMPLETE,
    RDM_DISC_LIST_FULL,   // more devices than the list has room for
    RDM_DISC_GAVE_UP,     // a limit above was reached; the list may miss devices
};

struct rdm_discovery {
    enum rdm_disc_status status;
    rdm_uid *found;           // caller's list
    size_t count;
    size_t capacity;
    uint32_t requests;        // sent so far

    // Internal.
    rdm_uid src;
    uint8_t port_id;
    uint8_t transaction;
    uint8_t un_mutes_left;
    uint8_t attempts;
    uint8_t dead_ends;
    bool muting;
    rdm_uid target;           // device being muted
    rdm_uid will_not_mute;    // the latest device that ignored the mute
    size_t depth;
    struct { rdm_uid lower, upper; } stack[49];   // 48 halvings of 48 bits
};

// Full discovery: un-mutes everything and fills the list from empty.
void rdm_discovery_start(struct rdm_discovery *d, rdm_uid src, uint8_t port_id,
                         rdm_uid *list, size_t capacity);

// Looks only for new devices. Known ones must still be muted from an earlier
// discovery; list already holds count of them. Does not notice removals.
void rdm_discovery_start_incremental(struct rdm_discovery *d, rdm_uid src,
                                     uint8_t port_id, rdm_uid *list, size_t count,
                                     size_t capacity);

// Sends at most one request. Call until it returns something other than
// RDM_DISC_RUNNING.
enum rdm_disc_status rdm_discovery_step(struct rdm_discovery *d,
                                        rdm_transact_fn transact, void *ctx);

#endif
