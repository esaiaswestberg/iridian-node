#include "artnet.h"

#include <stdio.h>
#include <string.h>

#include "bytes.h"

static const uint8_t ID[8] = {'A', 'r', 't', '-', 'N', 'e', 't', 0};

#define HEADER_SIZE 10      // ID and opcode
#define VERSION_OFFSET 10
#define BODY_OFFSET 12      // after the version

static void put_header(uint8_t *buf, uint16_t opcode) {
    memcpy(buf, ID, sizeof ID);
    put_le16(buf + 8, opcode);
}

static void put_header_version(uint8_t *buf, uint16_t opcode) {
    put_header(buf, opcode);
    put_be16(buf + VERSION_OFFSET, ARTNET_PROT_VER);
}

enum artnet_result artnet_get_opcode(const uint8_t *buf, size_t len, uint16_t *opcode) {
    if (len < sizeof ID || memcmp(buf, ID, sizeof ID) != 0) return ARTNET_ERR_NOT_ARTNET;
    if (len < HEADER_SIZE) return ARTNET_ERR_SHORT;
    *opcode = get_le16(buf + 8);
    return ARTNET_OK;
}

static enum artnet_result check_header(const uint8_t *buf, size_t len, uint16_t opcode,
                                       size_t min_len, bool has_version) {
    uint16_t op;
    enum artnet_result r = artnet_get_opcode(buf, len, &op);
    if (r != ARTNET_OK) return r;
    if (op != opcode) return ARTNET_ERR_OPCODE;
    if (len < min_len) return ARTNET_ERR_SHORT;
    if (has_version && get_be16(buf + VERSION_OFFSET) < ARTNET_PROT_VER)
        return ARTNET_ERR_VERSION;
    return ARTNET_OK;
}

// Text fields may come without their final zero.
static void get_text(char *out, const uint8_t *in, size_t size) {
    memcpy(out, in, size);
    out[size - 1] = 0;
}

static void put_text(uint8_t *out, const char *in, size_t size) {
    size_t n = 0;
    while (n < size - 1 && in[n]) n++;
    memcpy(out, in, n);
    memset(out + n, 0, size - n);
}

// --- ArtPoll ---

enum artnet_result artnet_parse_poll(const uint8_t *buf, size_t len, struct artnet_poll *p) {
    enum artnet_result r = check_header(buf, len, ARTNET_OP_POLL, ARTNET_POLL_MIN_SIZE, true);
    if (r != ARTNET_OK) return r;

    // Older senders leave out the last fields; those count as zero.
    uint8_t full[ARTNET_POLL_SIZE] = {0};
    memcpy(full, buf, len < sizeof full ? len : sizeof full);
    p->flags = full[12];
    p->diag_priority = full[13];
    p->target_top = get_be16(full + 14);
    p->target_bottom = get_be16(full + 16);
    p->esta = get_be16(full + 18);
    p->oem = get_be16(full + 20);
    return ARTNET_OK;
}

size_t artnet_build_poll(const struct artnet_poll *p, uint8_t *buf, size_t size) {
    if (size < ARTNET_POLL_SIZE) return 0;
    put_header_version(buf, ARTNET_OP_POLL);
    buf[12] = p->flags;
    buf[13] = p->diag_priority;
    put_be16(buf + 14, p->target_top);
    put_be16(buf + 16, p->target_bottom);
    put_be16(buf + 18, p->esta);
    put_be16(buf + 20, p->oem);
    return ARTNET_POLL_SIZE;
}

bool artnet_poll_wants(const struct artnet_poll *p, uint16_t port_address) {
    if (!(p->flags & ARTNET_POLL_TARGETED)) return true;
    return port_address >= p->target_bottom && port_address <= p->target_top;
}

// --- ArtPollReply ---

enum artnet_result artnet_parse_poll_reply(const uint8_t *buf, size_t len,
                                           struct artnet_poll_reply *r) {
    // This packet alone has no version field.
    enum artnet_result res = check_header(buf, len, ARTNET_OP_POLL_REPLY,
                                          ARTNET_POLL_REPLY_MIN_SIZE, false);
    if (res != ARTNET_OK) return res;

    uint8_t full[ARTNET_POLL_REPLY_SIZE] = {0};
    memcpy(full, buf, len < sizeof full ? len : sizeof full);
    if (get_be16(full + 172) > 4) return ARTNET_ERR_FIELD;

    memcpy(r->ip, full + 10, 4);
    r->firmware = get_be16(full + 16);
    r->net_switch = full[18];
    r->sub_switch = full[19];
    r->oem = get_be16(full + 20);
    r->status1 = full[23];
    r->esta = get_le16(full + 24);
    get_text(r->port_name, full + 26, sizeof r->port_name);
    get_text(r->long_name, full + 44, sizeof r->long_name);
    get_text(r->node_report, full + 108, sizeof r->node_report);
    r->num_ports = get_be16(full + 172);
    memcpy(r->port_types, full + 174, 4);
    memcpy(r->good_input, full + 178, 4);
    memcpy(r->good_output_a, full + 182, 4);
    memcpy(r->sw_in, full + 186, 4);
    memcpy(r->sw_out, full + 190, 4);
    r->acn_priority = full[194];
    r->style = full[200];
    memcpy(r->mac, full + 201, 6);
    memcpy(r->bind_ip, full + 207, 4);
    r->bind_index = full[211];
    r->status2 = full[212];
    memcpy(r->good_output_b, full + 213, 4);
    r->status3 = full[217];
    memcpy(r->default_uid, full + 218, 6);
    r->user = get_be16(full + 224);
    r->refresh_rate = get_be16(full + 226);
    r->queue_policy = full[228];
    return ARTNET_OK;
}

size_t artnet_build_poll_reply(const struct artnet_poll_reply *r, uint8_t *buf, size_t size) {
    if (size < ARTNET_POLL_REPLY_SIZE || r->num_ports > 4) return 0;
    memset(buf, 0, ARTNET_POLL_REPLY_SIZE);
    put_header(buf, ARTNET_OP_POLL_REPLY);
    memcpy(buf + 10, r->ip, 4);
    put_le16(buf + 14, ARTNET_UDP_PORT);
    put_be16(buf + 16, r->firmware);
    buf[18] = r->net_switch & 0x7F;
    buf[19] = r->sub_switch & 0x0F;
    put_be16(buf + 20, r->oem);
    buf[23] = r->status1;
    put_le16(buf + 24, r->esta);
    put_text(buf + 26, r->port_name, sizeof r->port_name);
    put_text(buf + 44, r->long_name, sizeof r->long_name);
    put_text(buf + 108, r->node_report, sizeof r->node_report);
    put_be16(buf + 172, r->num_ports);
    memcpy(buf + 174, r->port_types, 4);
    memcpy(buf + 178, r->good_input, 4);
    memcpy(buf + 182, r->good_output_a, 4);
    memcpy(buf + 186, r->sw_in, 4);
    memcpy(buf + 190, r->sw_out, 4);
    buf[194] = r->acn_priority;
    buf[200] = r->style;
    memcpy(buf + 201, r->mac, 6);
    memcpy(buf + 207, r->bind_ip, 4);
    buf[211] = r->bind_index;
    buf[212] = r->status2;
    memcpy(buf + 213, r->good_output_b, 4);
    buf[217] = r->status3;
    memcpy(buf + 218, r->default_uid, 6);
    put_be16(buf + 224, r->user);
    put_be16(buf + 226, r->refresh_rate);
    buf[228] = r->queue_policy;
    return ARTNET_POLL_REPLY_SIZE;
}

void artnet_poll_reply_set_output(struct artnet_poll_reply *r, uint16_t port_address,
                                  uint8_t bind_index) {
    r->net_switch = (port_address >> 8) & 0x7F;
    r->sub_switch = (port_address >> 4) & 0x0F;
    r->num_ports = 1;
    memset(r->port_types, 0, 4);
    memset(r->sw_in, 0, 4);
    memset(r->sw_out, 0, 4);
    r->port_types[0] = ARTNET_PORT_TYPE_OUTPUT_DMX;
    r->sw_out[0] = port_address & 0x0F;
    r->bind_index = bind_index;
}

void artnet_poll_reply_set_report(struct artnet_poll_reply *r, uint16_t code,
                                  unsigned counter, const char *text) {
    memset(r->node_report, 0, sizeof r->node_report);
    // %.49s: what is left of 63 characters after "#xxxx [yyyy] ".
    snprintf(r->node_report, sizeof r->node_report, "#%04x [%04u] %.49s",
             (unsigned)code, counter % 10000, text);
}

// --- ArtDmx ---

enum artnet_result artnet_parse_dmx(const uint8_t *buf, size_t len, struct artnet_dmx *d) {
    enum artnet_result r = check_header(buf, len, ARTNET_OP_DMX, ARTNET_DMX_HEADER_SIZE, true);
    if (r != ARTNET_OK) return r;

    uint16_t port_address = (uint16_t)((buf[15] << 8) | buf[14]);
    uint16_t length = get_be16(buf + 16);
    if (port_address > ARTNET_MAX_PORT_ADDR) return ARTNET_ERR_FIELD;
    if (length < 2 || length > 512) return ARTNET_ERR_FIELD;
    if (len < ARTNET_DMX_HEADER_SIZE + (size_t)length) return ARTNET_ERR_SHORT;

    d->sequence = buf[12];
    d->physical = buf[13];
    d->port_address = port_address;
    d->length = length;
    d->data = buf + ARTNET_DMX_HEADER_SIZE;
    return ARTNET_OK;
}

size_t artnet_build_dmx(const struct artnet_dmx *d, uint8_t *buf, size_t size) {
    if (d->port_address > ARTNET_MAX_PORT_ADDR || d->length < 1 || d->length > 512) return 0;
    uint16_t length = (uint16_t)(d->length + (d->length & 1));
    if (size < ARTNET_DMX_HEADER_SIZE + (size_t)length) return 0;

    put_header_version(buf, ARTNET_OP_DMX);
    buf[12] = d->sequence;
    buf[13] = d->physical;
    put_le16(buf + 14, d->port_address);
    put_be16(buf + 16, length);
    buf[ARTNET_DMX_HEADER_SIZE + length - 1] = 0;
    memcpy(buf + ARTNET_DMX_HEADER_SIZE, d->data, d->length);
    return ARTNET_DMX_HEADER_SIZE + (size_t)length;
}

bool artnet_sequence_ok(uint8_t last, uint8_t sequence) {
    if (last == 0 || sequence == 0) return true;
    int8_t diff = (int8_t)(uint8_t)(sequence - last);
    return diff >= 0 || diff <= -20;
}

// --- ArtAddress ---

enum artnet_result artnet_parse_address(const uint8_t *buf, size_t len,
                                        struct artnet_address *a) {
    enum artnet_result r = check_header(buf, len, ARTNET_OP_ADDRESS, ARTNET_ADDRESS_SIZE, true);
    if (r != ARTNET_OK) return r;
    if (buf[105] > 200 && buf[105] != ARTNET_PRIORITY_NO_CHANGE) return ARTNET_ERR_FIELD;

    a->net_switch = buf[BODY_OFFSET];
    a->bind_index = buf[13];
    get_text(a->port_name, buf + 14, sizeof a->port_name);
    get_text(a->long_name, buf + 32, sizeof a->long_name);
    memcpy(a->sw_in, buf + 96, 4);
    memcpy(a->sw_out, buf + 100, 4);
    a->sub_switch = buf[104];
    a->acn_priority = buf[105];
    a->command = buf[106];
    return ARTNET_OK;
}

size_t artnet_build_address(const struct artnet_address *a, uint8_t *buf, size_t size) {
    if (size < ARTNET_ADDRESS_SIZE) return 0;
    put_header_version(buf, ARTNET_OP_ADDRESS);
    buf[BODY_OFFSET] = a->net_switch;
    buf[13] = a->bind_index;
    put_text(buf + 14, a->port_name, sizeof a->port_name);
    put_text(buf + 32, a->long_name, sizeof a->long_name);
    memcpy(buf + 96, a->sw_in, 4);
    memcpy(buf + 100, a->sw_out, 4);
    buf[104] = a->sub_switch;
    buf[105] = a->acn_priority;
    buf[106] = a->command;
    return ARTNET_ADDRESS_SIZE;
}

static uint16_t apply_switch(uint8_t field, uint16_t current, uint16_t def,
                             unsigned shift, uint16_t mask) {
    uint16_t value;
    if (field & 0x80) value = field;
    else if (field == 0) value = (uint16_t)(def >> shift);
    else value = (uint16_t)(current >> shift);
    return (uint16_t)((value & mask) << shift);
}

uint16_t artnet_address_apply(const struct artnet_address *a, uint16_t current,
                              uint16_t default_address) {
    return apply_switch(a->net_switch, current, default_address, 8, 0x7F) |
           apply_switch(a->sub_switch, current, default_address, 4, 0x0F) |
           apply_switch(a->sw_out[0], current, default_address, 0, 0x0F);
}
