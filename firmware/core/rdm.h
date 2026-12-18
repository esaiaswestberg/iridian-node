// RDM packets (ANSI E1.20-2010): encode, decode, and discovery messages.
#ifndef RDM_H
#define RDM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RDM_SC             0xCC   // start code
#define RDM_SC_SUB_MESSAGE 0x01   // sub-start code

#define RDM_HEADER_SIZE 24                       // before the parameter data
#define RDM_MAX_PD      231
#define RDM_MIN_PACKET  (RDM_HEADER_SIZE + 2)    // + checksum
#define RDM_MAX_PACKET  (RDM_HEADER_SIZE + RDM_MAX_PD + 2)

// A UID is 48 bits: 16-bit manufacturer, then 32-bit device number.
typedef uint64_t rdm_uid;

#define RDM_UID_BROADCAST_ALL 0xFFFFFFFFFFFFull
#define RDM_UID_LAST_DEVICE   0xFFFFFFFFFFFEull  // top of the discovery range

static inline rdm_uid rdm_uid_make(uint16_t manufacturer, uint32_t device) {
    return ((rdm_uid)manufacturer << 32) | device;
}

static inline uint16_t rdm_uid_manufacturer(rdm_uid uid) { return (uint16_t)(uid >> 32); }
static inline uint32_t rdm_uid_device(rdm_uid uid) { return (uint32_t)uid; }

// To all devices, or to all devices of one manufacturer.
static inline bool rdm_uid_is_broadcast(rdm_uid uid) {
    return rdm_uid_device(uid) == 0xFFFFFFFFu;
}

// Whether a message sent to dest is meant for the device uid.
bool rdm_uid_matches(rdm_uid dest, rdm_uid uid);

enum rdm_cc {
    RDM_DISCOVERY_COMMAND          = 0x10,
    RDM_DISCOVERY_COMMAND_RESPONSE = 0x11,
    RDM_GET_COMMAND                = 0x20,
    RDM_GET_COMMAND_RESPONSE       = 0x21,
    RDM_SET_COMMAND                = 0x30,
    RDM_SET_COMMAND_RESPONSE       = 0x31,
};

enum rdm_response_type {
    RDM_ACK          = 0x00,
    RDM_ACK_TIMER    = 0x01,
    RDM_NACK_REASON  = 0x02,
    RDM_ACK_OVERFLOW = 0x03,
};

enum rdm_pid {
    RDM_PID_DISC_UNIQUE_BRANCH = 0x0001,
    RDM_PID_DISC_MUTE          = 0x0002,
    RDM_PID_DISC_UN_MUTE       = 0x0003,
    RDM_PID_QUEUED_MESSAGE     = 0x0020,
    RDM_PID_DEVICE_INFO        = 0x0060,
    RDM_PID_DMX_START_ADDRESS  = 0x00F0,
};

// Bits of the control field in mute and un-mute responses.
#define RDM_CONTROL_MANAGED_PROXY  0x0001
#define RDM_CONTROL_SUB_DEVICE     0x0002
#define RDM_CONTROL_BOOT_LOADER    0x0004
#define RDM_CONTROL_PROXIED_DEVICE 0x0008

struct rdm_msg {
    rdm_uid dest;
    rdm_uid src;
    uint8_t transaction;
    uint8_t port_or_type;    // requests: port ID, 1-255. responses: rdm_response_type
    uint8_t message_count;
    uint16_t sub_device;
    uint8_t cc;              // rdm_cc
    uint16_t pid;
    uint8_t pdl;             // bytes used in pd
    uint8_t pd[RDM_MAX_PD];
};

enum rdm_result {
    RDM_OK,
    RDM_ERR_SHORT,        // fewer bytes than a packet needs
    RDM_ERR_START_CODE,   // start code or sub-start code is not RDM's
    RDM_ERR_LENGTH,       // message length and parameter length disagree
    RDM_ERR_CHECKSUM,
    RDM_ERR_FIELD,        // a field has a value that is not allowed
};

static inline bool rdm_cc_is_response(uint8_t cc) { return cc & 1; }

// Writes the packet, start code to checksum. Returns its length, or 0 if the
// message is not valid or does not fit.
size_t rdm_encode(const struct rdm_msg *msg, uint8_t *buf, size_t size);

// Reads a packet that begins with its start code. Bytes after the checksum are
// ignored (line noise while the direction turns around).
enum rdm_result rdm_decode(const uint8_t *buf, size_t len, struct rdm_msg *msg);

// Whether resp is the answer to req: right devices, transaction and parameter.
bool rdm_is_response_to(const struct rdm_msg *req, const struct rdm_msg *resp);

// --- Discovery messages ---

// Asks every un-muted device from lower to upper (both included) to answer.
void rdm_make_disc_unique_branch(struct rdm_msg *msg, rdm_uid src, uint8_t port_id,
                                 uint8_t transaction, rdm_uid lower, rdm_uid upper);
// dest may be one device or a broadcast.
void rdm_make_disc_mute(struct rdm_msg *msg, rdm_uid src, uint8_t port_id,
                        uint8_t transaction, rdm_uid dest);
void rdm_make_disc_un_mute(struct rdm_msg *msg, rdm_uid src, uint8_t port_id,
                           uint8_t transaction, rdm_uid dest);

struct rdm_mute_info {
    uint16_t control;        // RDM_CONTROL_ bits
    bool has_binding;
    rdm_uid binding;         // main port of a device with several ports
};

// Reads the answer to a mute or un-mute.
bool rdm_parse_mute_response(const struct rdm_msg *msg, struct rdm_mute_info *info);

// The answer to DISC_UNIQUE_BRANCH has its own format with no break and no
// header: up to 7 x 0xFE, 0xAA, then the UID and a checksum, with each byte
// sent twice (once OR 0xAA, once OR 0x55) so that collisions can be noticed.
#define RDM_DUB_PREAMBLE      7
#define RDM_DUB_RESPONSE_SIZE (RDM_DUB_PREAMBLE + 1 + 12 + 4)

void rdm_dub_encode(rdm_uid uid, uint8_t buf[RDM_DUB_RESPONSE_SIZE]);

// Any error means a collision or a damaged answer: somebody is there.
enum rdm_result rdm_dub_decode(const uint8_t *buf, size_t len, rdm_uid *uid);

#endif
