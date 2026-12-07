#include "rdm.h"

#include <string.h>

#include "bytes.h"

// Slot numbers (E1.20 table 6-3).
enum {
    SLOT_START = 0,
    SLOT_SUB_START = 1,
    SLOT_LENGTH = 2,
    SLOT_DEST = 3,
    SLOT_SRC = 9,
    SLOT_TRANSACTION = 15,
    SLOT_PORT_OR_TYPE = 16,
    SLOT_MESSAGE_COUNT = 17,
    SLOT_SUB_DEVICE = 18,
    SLOT_CC = 20,
    SLOT_PID = 21,
    SLOT_PDL = 23,
    SLOT_PD = 24,
};

static uint16_t sum(const uint8_t *buf, size_t len) {
    uint16_t s = 0;
    for (size_t i = 0; i < len; i++) s = (uint16_t)(s + buf[i]);
    return s;
}

static bool fields_valid(const struct rdm_msg *m) {
    switch (m->cc) {
    case RDM_DISCOVERY_COMMAND:
    case RDM_GET_COMMAND:
    case RDM_SET_COMMAND:
        return m->port_or_type >= 1 && !rdm_uid_is_broadcast(m->src);
    case RDM_DISCOVERY_COMMAND_RESPONSE:
        return m->port_or_type == RDM_ACK && !rdm_uid_is_broadcast(m->src);
    case RDM_GET_COMMAND_RESPONSE:
    case RDM_SET_COMMAND_RESPONSE:
        return m->port_or_type <= RDM_ACK_OVERFLOW && !rdm_uid_is_broadcast(m->src);
    default:
        return false;
    }
}

bool rdm_uid_matches(rdm_uid dest, rdm_uid uid) {
    if (dest == uid || dest == RDM_UID_BROADCAST_ALL) return true;
    return rdm_uid_is_broadcast(dest) &&
           rdm_uid_manufacturer(dest) == rdm_uid_manufacturer(uid);
}

size_t rdm_encode(const struct rdm_msg *msg, uint8_t *buf, size_t size) {
    size_t length = RDM_HEADER_SIZE + (size_t)msg->pdl;
    if (msg->pdl > RDM_MAX_PD || size < length + 2) return 0;
    if (msg->dest > RDM_UID_BROADCAST_ALL || msg->src > RDM_UID_BROADCAST_ALL) return 0;
    if (!fields_valid(msg)) return 0;

    buf[SLOT_START] = RDM_SC;
    buf[SLOT_SUB_START] = RDM_SC_SUB_MESSAGE;
    buf[SLOT_LENGTH] = (uint8_t)length;
    put_be48(buf + SLOT_DEST, msg->dest);
    put_be48(buf + SLOT_SRC, msg->src);
    buf[SLOT_TRANSACTION] = msg->transaction;
    buf[SLOT_PORT_OR_TYPE] = msg->port_or_type;
    buf[SLOT_MESSAGE_COUNT] = msg->message_count;
    put_be16(buf + SLOT_SUB_DEVICE, msg->sub_device);
    buf[SLOT_CC] = msg->cc;
    put_be16(buf + SLOT_PID, msg->pid);
    buf[SLOT_PDL] = msg->pdl;
    memcpy(buf + SLOT_PD, msg->pd, msg->pdl);
    put_be16(buf + length, sum(buf, length));
    return length + 2;
}

enum rdm_result rdm_decode(const uint8_t *buf, size_t len, struct rdm_msg *msg) {
    if (len < RDM_MIN_PACKET) return RDM_ERR_SHORT;
    if (buf[SLOT_START] != RDM_SC || buf[SLOT_SUB_START] != RDM_SC_SUB_MESSAGE)
        return RDM_ERR_START_CODE;

    size_t length = buf[SLOT_LENGTH];
    if (length < RDM_HEADER_SIZE) return RDM_ERR_LENGTH;
    if (len < length + 2) return RDM_ERR_SHORT;
    if (get_be16(buf + length) != sum(buf, length)) return RDM_ERR_CHECKSUM;
    if (length != RDM_HEADER_SIZE + (size_t)buf[SLOT_PDL]) return RDM_ERR_LENGTH;

    msg->dest = get_be48(buf + SLOT_DEST);
    msg->src = get_be48(buf + SLOT_SRC);
    msg->transaction = buf[SLOT_TRANSACTION];
    msg->port_or_type = buf[SLOT_PORT_OR_TYPE];
    msg->message_count = buf[SLOT_MESSAGE_COUNT];
    msg->sub_device = get_be16(buf + SLOT_SUB_DEVICE);
    msg->cc = buf[SLOT_CC];
    msg->pid = get_be16(buf + SLOT_PID);
    msg->pdl = buf[SLOT_PDL];
    memcpy(msg->pd, buf + SLOT_PD, msg->pdl);
    return fields_valid(msg) ? RDM_OK : RDM_ERR_FIELD;
}

bool rdm_is_response_to(const struct rdm_msg *req, const struct rdm_msg *resp) {
    if (resp->src != req->dest || resp->dest != req->src) return false;
    if (resp->transaction != req->transaction) return false;
    // A queued message answers with whatever message was waiting, which may be
    // the delayed reply to a GET or to a SET.
    if (req->cc == RDM_GET_COMMAND && req->pid == RDM_PID_QUEUED_MESSAGE)
        return resp->cc == RDM_GET_COMMAND_RESPONSE || resp->cc == RDM_SET_COMMAND_RESPONSE;
    return resp->cc == req->cc + 1 && resp->pid == req->pid;
}

static void make_discovery(struct rdm_msg *msg, rdm_uid src, uint8_t port_id,
                           uint8_t transaction, rdm_uid dest, uint16_t pid) {
    *msg = (struct rdm_msg){
        .dest = dest,
        .src = src,
        .transaction = transaction,
        .port_or_type = port_id,
        .cc = RDM_DISCOVERY_COMMAND,
        .pid = pid,
    };
}

void rdm_make_disc_unique_branch(struct rdm_msg *msg, rdm_uid src, uint8_t port_id,
                                 uint8_t transaction, rdm_uid lower, rdm_uid upper) {
    make_discovery(msg, src, port_id, transaction, RDM_UID_BROADCAST_ALL,
                   RDM_PID_DISC_UNIQUE_BRANCH);
    msg->pdl = 12;
    put_be48(msg->pd, lower);
    put_be48(msg->pd + 6, upper);
}

void rdm_make_disc_mute(struct rdm_msg *msg, rdm_uid src, uint8_t port_id,
                        uint8_t transaction, rdm_uid dest) {
    make_discovery(msg, src, port_id, transaction, dest, RDM_PID_DISC_MUTE);
}

void rdm_make_disc_un_mute(struct rdm_msg *msg, rdm_uid src, uint8_t port_id,
                           uint8_t transaction, rdm_uid dest) {
    make_discovery(msg, src, port_id, transaction, dest, RDM_PID_DISC_UN_MUTE);
}

bool rdm_parse_mute_response(const struct rdm_msg *msg, struct rdm_mute_info *info) {
    if (msg->cc != RDM_DISCOVERY_COMMAND_RESPONSE) return false;
    if (msg->pid != RDM_PID_DISC_MUTE && msg->pid != RDM_PID_DISC_UN_MUTE) return false;
    if (msg->pdl != 2 && msg->pdl != 8) return false;
    info->control = get_be16(msg->pd);
    info->has_binding = msg->pdl == 8;
    info->binding = info->has_binding ? get_be48(msg->pd + 2) : 0;
    return true;
}

static void encode_pairs(uint8_t *out, const uint8_t *in, size_t n) {
    for (size_t i = 0; i < n; i++) {
        out[2 * i] = in[i] | 0xAA;
        out[2 * i + 1] = in[i] | 0x55;
    }
}

static bool decode_pairs(uint8_t *out, const uint8_t *in, size_t n) {
    for (size_t i = 0; i < n; i++) {
        // Bits the encoding always sets; if they are missing it is damaged.
        if ((in[2 * i] & 0xAA) != 0xAA || (in[2 * i + 1] & 0x55) != 0x55) return false;
        out[i] = in[2 * i] & in[2 * i + 1];
    }
    return true;
}

void rdm_dub_encode(rdm_uid uid, uint8_t buf[RDM_DUB_RESPONSE_SIZE]) {
    memset(buf, 0xFE, RDM_DUB_PREAMBLE);
    buf[RDM_DUB_PREAMBLE] = 0xAA;

    uint8_t *euid = buf + RDM_DUB_PREAMBLE + 1;
    uint8_t raw[6];
    put_be48(raw, uid);
    encode_pairs(euid, raw, 6);
    put_be16(raw, sum(euid, 12));   // the sum is of the encoded bytes
    encode_pairs(euid + 12, raw, 2);
}

enum rdm_result rdm_dub_decode(const uint8_t *buf, size_t len, rdm_uid *uid) {
    size_t i = 0;
    while (i < len && i < RDM_DUB_PREAMBLE && buf[i] == 0xFE) i++;
    if (i == len) return RDM_ERR_SHORT;
    if (buf[i] != 0xAA) return RDM_ERR_START_CODE;
    i++;
    if (len - i < 16) return RDM_ERR_SHORT;

    uint8_t raw[8];
    if (!decode_pairs(raw, buf + i, 8)) return RDM_ERR_CHECKSUM;
    if (get_be16(raw + 6) != sum(buf + i, 12)) return RDM_ERR_CHECKSUM;

    rdm_uid u = get_be48(raw);
    if (rdm_uid_is_broadcast(u)) return RDM_ERR_FIELD;
    *uid = u;
    return RDM_OK;
}
