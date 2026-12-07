#include "sacn.h"

#include <string.h>

#include "bytes.h"

// Where each part of the packet starts.
enum {
    ROOT = 16,
    FRAMING = 38,
    DMP = 115,
    PROPERTY_COUNT = 123,
    START_CODE = 125,
};

#define VECTOR_ROOT_DATA     0x00000004u
#define VECTOR_ROOT_EXTENDED 0x00000008u
#define VECTOR_FRAMING_DATA  0x00000002u
#define VECTOR_DMP_SET       0x02

#define OPTION_PREVIEW    0x80
#define OPTION_TERMINATED 0x40
#define OPTION_FORCE_SYNC 0x20

static const uint8_t PREAMBLE[16] = {
    0x00, 0x10, 0x00, 0x00,
    'A', 'S', 'C', '-', 'E', '1', '.', '1', '7', 0, 0, 0,
};

// Each part starts with 0x7 and its length, counted from its own start to the
// end of the packet.
static bool length_ok(const uint8_t *buf, size_t part, size_t total) {
    return get_be16(buf + part) == (0x7000u | (total - part));
}

enum sacn_result sacn_parse_data(const uint8_t *buf, size_t len, struct sacn_data *d) {
    if (len < sizeof PREAMBLE || memcmp(buf, PREAMBLE, sizeof PREAMBLE) != 0)
        return SACN_ERR_NOT_SACN;
    if (len < FRAMING) return SACN_ERR_SHORT;
    uint32_t vector = get_be32(buf + ROOT + 2);
    if (vector == VECTOR_ROOT_EXTENDED) return SACN_ERR_NOT_DATA;
    if (vector != VECTOR_ROOT_DATA) return SACN_ERR_FIELD;
    if (len < SACN_HEADER_SIZE) return SACN_ERR_SHORT;

    // The count includes the start code.
    size_t count = get_be16(buf + PROPERTY_COUNT);
    if (count < 1 || count > 513) return SACN_ERR_FIELD;
    size_t total = START_CODE + count;
    if (len < total) return SACN_ERR_SHORT;
    if (!length_ok(buf, ROOT, total) || !length_ok(buf, FRAMING, total) ||
        !length_ok(buf, DMP, total))
        return SACN_ERR_LENGTH;

    if (get_be32(buf + FRAMING + 2) != VECTOR_FRAMING_DATA) return SACN_ERR_FIELD;
    if (buf[DMP + 2] != VECTOR_DMP_SET || buf[DMP + 3] != 0xA1) return SACN_ERR_FIELD;
    if (get_be16(buf + DMP + 4) != 0 || get_be16(buf + DMP + 6) != 1) return SACN_ERR_FIELD;

    uint8_t priority = buf[108];
    uint16_t universe = get_be16(buf + 113);
    if (priority > SACN_MAX_PRIORITY) return SACN_ERR_FIELD;
    if (universe < SACN_MIN_UNIVERSE || universe > SACN_MAX_UNIVERSE) return SACN_ERR_FIELD;

    memcpy(d->cid, buf + 22, sizeof d->cid);
    memcpy(d->source_name, buf + 44, sizeof d->source_name);
    d->source_name[sizeof d->source_name - 1] = 0;
    d->priority = priority;
    d->sync_address = get_be16(buf + 109);
    d->sequence = buf[111];
    d->preview = buf[112] & OPTION_PREVIEW;
    d->terminated = buf[112] & OPTION_TERMINATED;
    d->force_sync = buf[112] & OPTION_FORCE_SYNC;
    d->universe = universe;
    d->start_code = buf[START_CODE];
    d->slot_count = (uint16_t)(count - 1);
    d->slots = buf + SACN_HEADER_SIZE;
    return SACN_OK;
}

bool sacn_sequence_ok(uint8_t last, uint8_t sequence) {
    int8_t diff = (int8_t)(uint8_t)(sequence - last);
    return diff > 0 || diff <= -20;
}

bool sacn_multicast_ip(uint16_t universe, uint8_t ip[4]) {
    if (universe < SACN_MIN_UNIVERSE || universe > SACN_MAX_UNIVERSE) return false;
    ip[0] = 239;
    ip[1] = 255;
    put_be16(ip + 2, universe);
    return true;
}
