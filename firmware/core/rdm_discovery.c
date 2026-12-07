#include "rdm_discovery.h"

#define STACK_SIZE (sizeof((struct rdm_discovery *)0)->stack / \
                    sizeof((struct rdm_discovery *)0)->stack[0])

void rdm_discovery_start_incremental(struct rdm_discovery *d, rdm_uid src,
                                     uint8_t port_id, rdm_uid *list, size_t count,
                                     size_t capacity) {
    *d = (struct rdm_discovery){
        .status = RDM_DISC_RUNNING,
        .found = list,
        .count = count,
        .capacity = capacity,
        .src = src,
        .port_id = port_id,
        .will_not_mute = RDM_UID_BROADCAST_ALL,   // none
        .depth = 1,
    };
    d->stack[0].lower = 0;
    d->stack[0].upper = RDM_UID_LAST_DEVICE;
}

void rdm_discovery_start(struct rdm_discovery *d, rdm_uid src, uint8_t port_id,
                         rdm_uid *list, size_t capacity) {
    rdm_discovery_start_incremental(d, src, port_id, list, 0, capacity);
    d->un_mutes_left = RDM_DISC_UN_MUTE_REPEATS;
}

static bool is_found(const struct rdm_discovery *d, rdm_uid uid) {
    for (size_t i = 0; i < d->count; i++)
        if (d->found[i] == uid) return true;
    return false;
}

static enum rdm_line send(struct rdm_discovery *d, const struct rdm_msg *msg,
                          enum rdm_expect expect, rdm_transact_fn transact, void *ctx,
                          uint8_t *resp, size_t resp_size, size_t *resp_len) {
    uint8_t req[RDM_MAX_PACKET];
    size_t req_len = rdm_encode(msg, req, sizeof req);
    d->transaction++;
    d->requests++;
    *resp_len = 0;
    if (req_len == 0) {   // bad src or port_id: nothing can be sent
        d->status = RDM_DISC_GAVE_UP;
        return RDM_LINE_TIMEOUT;
    }
    return transact(ctx, expect, req, req_len, resp, resp_size, resp_len);
}

// Finished with the range on top of the stack.
static void pop(struct rdm_discovery *d) {
    d->depth--;
    d->attempts = 0;
    d->muting = false;
}

// Several devices in the range on top: replace it with its two halves, the
// upper one first. The range always holds at least two UIDs here.
static void split(struct rdm_discovery *d) {
    rdm_uid lower = d->stack[d->depth - 1].lower;
    rdm_uid upper = d->stack[d->depth - 1].upper;
    rdm_uid mid = (lower + upper) / 2;
    d->attempts = 0;
    d->muting = false;
    if (d->depth == STACK_SIZE) {   // cannot happen with 48-bit UIDs
        d->status = RDM_DISC_GAVE_UP;
        return;
    }
    d->stack[d->depth - 1].upper = mid;
    d->stack[d->depth].lower = mid + 1;
    d->stack[d->depth].upper = upper;
    d->depth++;
}

static void start_mute(struct rdm_discovery *d, rdm_uid uid) {
    d->muting = true;
    d->attempts = 0;
    d->target = uid;
}

static void step_branch(struct rdm_discovery *d, rdm_transact_fn transact, void *ctx) {
    rdm_uid lower = d->stack[d->depth - 1].lower;
    rdm_uid upper = d->stack[d->depth - 1].upper;
    struct rdm_msg msg;
    uint8_t resp[RDM_MAX_PACKET];
    size_t resp_len;

    rdm_make_disc_unique_branch(&msg, d->src, d->port_id, d->transaction, lower, upper);
    enum rdm_line line = send(d, &msg, RDM_EXPECT_DUB, transact, ctx,
                              resp, sizeof resp, &resp_len);

    if (line == RDM_LINE_TIMEOUT) {
        if (++d->attempts >= RDM_DISC_BRANCH_ATTEMPTS) pop(d);
        return;
    }

    rdm_uid uid;
    bool readable = line == RDM_LINE_RESPONSE &&
                    rdm_dub_decode(resp, resp_len, &uid) == RDM_OK &&
                    uid >= lower && uid <= upper;
    // A device already muted, or one that will not mute, should not be asked
    // again; narrowing the range gets past it.
    if (readable && !is_found(d, uid) && uid != d->will_not_mute)
        start_mute(d, uid);
    else
        split(d);
}

static void step_mute(struct rdm_discovery *d, rdm_transact_fn transact, void *ctx) {
    bool single = d->stack[d->depth - 1].lower == d->stack[d->depth - 1].upper;
    struct rdm_msg msg, answer;
    struct rdm_mute_info info;
    uint8_t resp[RDM_MAX_PACKET];
    size_t resp_len;

    rdm_make_disc_mute(&msg, d->src, d->port_id, d->transaction, d->target);
    enum rdm_line line = send(d, &msg, RDM_EXPECT_PACKET, transact, ctx,
                              resp, sizeof resp, &resp_len);

    bool muted = line == RDM_LINE_RESPONSE &&
                 rdm_decode(resp, resp_len, &answer) == RDM_OK &&
                 rdm_is_response_to(&msg, &answer) &&
                 rdm_parse_mute_response(&answer, &info);

    if (muted) {
        if (!is_found(d, d->target)) {
            if (d->count == d->capacity) {
                d->status = RDM_DISC_LIST_FULL;
                return;
            }
            d->found[d->count++] = d->target;
            d->dead_ends = 0;
        }
        if (single) {
            pop(d);
        } else {
            d->muting = false;   // ask the same range again
            d->attempts = 0;
        }
        return;
    }

    if (++d->attempts < RDM_DISC_MUTE_ATTEMPTS) return;
    if (single) {
        pop(d);
        if (++d->dead_ends >= RDM_DISC_MAX_DEAD_ENDS) d->status = RDM_DISC_GAVE_UP;
    } else {
        d->will_not_mute = d->target;
        split(d);
    }
}

enum rdm_disc_status rdm_discovery_step(struct rdm_discovery *d,
                                        rdm_transact_fn transact, void *ctx) {
    if (d->status != RDM_DISC_RUNNING) return d->status;

    if (d->requests >= RDM_DISC_MAX_REQUESTS) {
        d->status = RDM_DISC_GAVE_UP;
    } else if (d->un_mutes_left > 0) {
        struct rdm_msg msg;
        uint8_t resp[1];
        size_t resp_len;
        d->un_mutes_left--;
        rdm_make_disc_un_mute(&msg, d->src, d->port_id, d->transaction,
                              RDM_UID_BROADCAST_ALL);
        send(d, &msg, RDM_EXPECT_NOTHING, transact, ctx, resp, sizeof resp, &resp_len);
    } else {
        rdm_uid lower = d->stack[d->depth - 1].lower;
        if (!d->muting && lower == d->stack[d->depth - 1].upper) start_mute(d, lower);

        if (d->muting)
            step_mute(d, transact, ctx);
        else
            step_branch(d, transact, ctx);

        if (d->status == RDM_DISC_RUNNING && d->depth == 0) d->status = RDM_DISC_COMPLETE;
    }
    return d->status;
}
