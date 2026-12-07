// Art-Net 4 packets (protocol release 1.4, document revision 1.4dp):
// ArtPoll, ArtPollReply, ArtDmx and ArtAddress.
// Art-Net(TM) Designed by and Copyright Artistic Licence.
#ifndef ARTNET_H
#define ARTNET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ARTNET_UDP_PORT      0x1936   // 6454
#define ARTNET_PROT_VER      14
#define ARTNET_MAX_PORT_ADDR 0x7FFF

enum artnet_opcode {
    ARTNET_OP_POLL       = 0x2000,
    ARTNET_OP_POLL_REPLY = 0x2100,
    ARTNET_OP_DMX        = 0x5000,
    ARTNET_OP_ADDRESS    = 0x6000,
};

enum artnet_result {
    ARTNET_OK,
    ARTNET_ERR_NOT_ARTNET,   // no "Art-Net" at the start
    ARTNET_ERR_OPCODE,       // a different kind of Art-Net packet
    ARTNET_ERR_VERSION,      // protocol version below 14
    ARTNET_ERR_SHORT,        // fewer bytes than the packet needs
    ARTNET_ERR_FIELD,        // a field has a value that is not allowed
};

// A Port-Address is Art-Net's universe number, 15 bits: net (7), sub-net (4),
// universe (4).
static inline uint16_t artnet_port_address(uint8_t net, uint8_t sub_net, uint8_t universe) {
    return (uint16_t)(((net & 0x7F) << 8) | ((sub_net & 0x0F) << 4) | (universe & 0x0F));
}

// Finds which parser to use.
enum artnet_result artnet_get_opcode(const uint8_t *buf, size_t len, uint16_t *opcode);

// Builders return the packet length, or 0 if it does not fit or is not valid.

// --- ArtPoll: "who is there?" ---

#define ARTNET_POLL_MIN_SIZE 14
#define ARTNET_POLL_SIZE     22

#define ARTNET_POLL_TARGETED     0x20
#define ARTNET_POLL_VLC_OFF      0x10
#define ARTNET_POLL_DIAG_UNICAST 0x08
#define ARTNET_POLL_DIAG         0x04
#define ARTNET_POLL_ON_CHANGE    0x02

struct artnet_poll {
    uint8_t flags;            // ARTNET_POLL_ bits
    uint8_t diag_priority;
    uint16_t target_top;      // Port-Address range, used if ARTNET_POLL_TARGETED
    uint16_t target_bottom;
    uint16_t esta;
    uint16_t oem;
};

enum artnet_result artnet_parse_poll(const uint8_t *buf, size_t len, struct artnet_poll *p);
size_t artnet_build_poll(const struct artnet_poll *p, uint8_t *buf, size_t size);

// Whether a port on this Port-Address must answer the poll.
bool artnet_poll_wants(const struct artnet_poll *p, uint16_t port_address);

// --- ArtPollReply: "I am here, and this is my port" ---
// We have five ports and a reply holds at most four, so we send one reply per
// port, told apart by bind_index (1 to 5).

#define ARTNET_POLL_REPLY_MIN_SIZE 207
#define ARTNET_POLL_REPLY_SIZE     239
#define ARTNET_PORT_NAME_SIZE      18   // including the final zero
#define ARTNET_LONG_NAME_SIZE      64
#define ARTNET_REPORT_SIZE         64

#define ARTNET_STATUS1_INDICATORS_NORMAL 0xC0
#define ARTNET_STATUS1_INDICATORS_MUTE   0x80
#define ARTNET_STATUS1_INDICATORS_LOCATE 0x40
#define ARTNET_STATUS1_NET_PROGRAMMED    0x20
#define ARTNET_STATUS1_RDM               0x02

#define ARTNET_STATUS2_RDM_CONTROL   0x80
#define ARTNET_STATUS2_OUTPUT_STYLE  0x40
#define ARTNET_STATUS2_SACN          0x10
#define ARTNET_STATUS2_15BIT         0x08
#define ARTNET_STATUS2_DHCP_CAPABLE  0x04
#define ARTNET_STATUS2_DHCP_USED     0x02
#define ARTNET_STATUS2_WEB           0x01

#define ARTNET_STATUS3_FAIL_HOLD         0x00
#define ARTNET_STATUS3_FAIL_ZERO         0x40
#define ARTNET_STATUS3_FAIL_PROGRAMMABLE 0x20

#define ARTNET_PORT_TYPE_OUTPUT_DMX 0x80

#define ARTNET_GOOD_OUTPUT_A_ACTIVE 0x80
#define ARTNET_GOOD_OUTPUT_A_SACN   0x01

#define ARTNET_GOOD_OUTPUT_B_RDM_OFF        0x80
#define ARTNET_GOOD_OUTPUT_B_CONTINUOUS     0x40
#define ARTNET_GOOD_OUTPUT_B_NO_DISCOVERY   0x20
#define ARTNET_GOOD_OUTPUT_B_NO_BACKGROUND  0x10

#define ARTNET_STYLE_NODE 0x00

struct artnet_poll_reply {
    uint8_t ip[4];
    uint16_t firmware;
    uint8_t net_switch;
    uint8_t sub_switch;
    uint16_t oem;
    uint8_t status1;
    uint16_t esta;
    char port_name[ARTNET_PORT_NAME_SIZE];
    char long_name[ARTNET_LONG_NAME_SIZE];     // the same in all our replies
    char node_report[ARTNET_REPORT_SIZE];
    uint16_t num_ports;                        // 0 to 4
    uint8_t port_types[4];
    uint8_t good_input[4];
    uint8_t good_output_a[4];
    uint8_t sw_in[4];
    uint8_t sw_out[4];
    uint8_t acn_priority;
    uint8_t style;
    uint8_t mac[6];
    uint8_t bind_ip[4];
    uint8_t bind_index;
    uint8_t status2;
    uint8_t good_output_b[4];
    uint8_t status3;
    uint8_t default_uid[6];
    uint16_t user;
    uint16_t refresh_rate;
    uint8_t queue_policy;
};

enum artnet_result artnet_parse_poll_reply(const uint8_t *buf, size_t len,
                                           struct artnet_poll_reply *r);
size_t artnet_build_poll_reply(const struct artnet_poll_reply *r, uint8_t *buf, size_t size);

// Makes r describe one DMX output port. bind_index counts from 1.
void artnet_poll_reply_set_output(struct artnet_poll_reply *r, uint16_t port_address,
                                  uint8_t bind_index);

// Fills node_report as "#0001 [0042] text".
void artnet_poll_reply_set_report(struct artnet_poll_reply *r, uint16_t code,
                                  unsigned counter, const char *text);

// --- ArtDmx: light levels for one universe ---

#define ARTNET_DMX_HEADER_SIZE 18
#define ARTNET_DMX_MAX_SIZE    (ARTNET_DMX_HEADER_SIZE + 512)

struct artnet_dmx {
    uint8_t sequence;         // 1-255, or 0 if the sender does not count
    uint8_t physical;
    uint16_t port_address;
    uint16_t length;          // 2 to 512
    const uint8_t *data;      // when parsed: points into the packet
};

// The standard says the length "should" be even, so odd ones are accepted.
enum artnet_result artnet_parse_dmx(const uint8_t *buf, size_t len, struct artnet_dmx *d);
// An odd length is sent with one extra zero channel.
size_t artnet_build_dmx(const struct artnet_dmx *d, uint8_t *buf, size_t size);

// False for a packet that arrived late, after a newer one. Art-Net gives no
// rule for this; we ignore packets up to 19 behind, like sACN does.
bool artnet_sequence_ok(uint8_t last, uint8_t sequence);

// --- ArtAddress: changes settings ---

#define ARTNET_ADDRESS_SIZE 107

#define ARTNET_AC_NONE         0x00
#define ARTNET_AC_CANCEL_MERGE 0x01
#define ARTNET_AC_LED_NORMAL   0x02
#define ARTNET_AC_LED_MUTE     0x03
#define ARTNET_AC_LED_LOCATE   0x04
#define ARTNET_AC_FAIL_HOLD    0x08
#define ARTNET_AC_FAIL_ZERO    0x09
#define ARTNET_AC_ARTNET_SEL0  0x60
#define ARTNET_AC_ACN_SEL0     0x70
#define ARTNET_AC_CLEAR_OP0    0x90
#define ARTNET_AC_RDM_ENABLE0  0xC0
#define ARTNET_AC_RDM_DISABLE0 0xD0

#define ARTNET_PRIORITY_NO_CHANGE 255

struct artnet_address {
    uint8_t net_switch;
    uint8_t bind_index;       // which of our ports: 1 to 5 (0 also means 1)
    char port_name[ARTNET_PORT_NAME_SIZE];   // empty = no change
    char long_name[ARTNET_LONG_NAME_SIZE];   // empty = no change
    uint8_t sw_in[4];
    uint8_t sw_out[4];
    uint8_t sub_switch;
    uint8_t acn_priority;     // 0-200, or ARTNET_PRIORITY_NO_CHANGE
    uint8_t command;          // ARTNET_AC_
};

enum artnet_result artnet_parse_address(const uint8_t *buf, size_t len,
                                        struct artnet_address *a);
size_t artnet_build_address(const struct artnet_address *a, uint8_t *buf, size_t size);

// The port's new Port-Address. Each of net, sub-net and universe is set if its
// top bit is 1, put back to the default if it is 0x00, or else left alone.
uint16_t artnet_address_apply(const struct artnet_address *a, uint16_t current,
                              uint16_t default_address);

#endif
