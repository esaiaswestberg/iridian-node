// Where light levels come from: takes Art-Net and sACN packets and levels from
// USB, works out which port they are for and which sender to listen to, and
// answers Art-Net's questions. Plain logic; the caller does the networking.
#ifndef NODE_H
#define NODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "artnet.h"
#include "dmx.h"
#include "sacn.h"
#include "signal_loss.h"

#define NODE_FIRMWARE_VERSION 0x0001
#define NODE_OEM  0x00FF    // "unknown": we have no Art-Net OEM code yet
#define NODE_ESTA 0x7FF0    // for prototypes: we have no ESTA ID yet

// Which protocol a port listens to.
enum node_accept { NODE_ACCEPT_BOTH, NODE_ACCEPT_ARTNET, NODE_ACCEPT_SACN };

// Art-Net has no priorities, so it gets sACN's default.
#define NODE_ARTNET_PRIORITY 100
// USB levels come only in USB mode, so they win over what is left of Ethernet.
#define NODE_USB_PRIORITY    255

// A USB source silent for this long is lost.
#define NODE_USB_TIMEOUT_MS  2500u

enum node_source_kind { NODE_SOURCE_NONE, NODE_SOURCE_ARTNET, NODE_SOURCE_SACN,
                        NODE_SOURCE_USB };

// The sender a port listens to. One at a time: the highest priority wins. On a
// tie sACN beats Art-Net, and then the lowest ID wins. This does not depend on
// who came first, so the same senders always give the same result.
struct node_source {
    enum node_source_kind kind;
    uint8_t id[SACN_CID_SIZE];   // sACN: the CID. Art-Net: the IP address
    uint8_t priority;
    uint8_t sequence;
    uint32_t last_ms;
};

struct node_port {
    uint16_t universe;           // for both protocols. sACN has no universe 0
    enum node_accept accept;
    struct signal_loss_config loss;   // timeout_ms is for Art-Net
    char name[ARTNET_PORT_NAME_SIZE];
    struct node_source source;
};

struct node_io {
    // Sends a UDP packet from and to the Art-Net port.
    void (*send)(const uint8_t ip[4], const uint8_t *buf, size_t len);
    void (*levels)(int port, const uint8_t *slots, size_t len, uint32_t now_ms);
    void (*terminated)(int port);
    void (*set_loss)(int port, struct signal_loss_config config);
    // A port's universe changed: join its sACN group.
    void (*universe)(int port, uint16_t universe);
    uint32_t (*random)(void);
};

#define NODE_MAX_REPLIES 8       // controllers waiting for an answer

struct node {
    const struct node_io *io;
    uint8_t ip[4];
    uint8_t mac[6];
    bool dhcp;                   // the address came from DHCP
    char long_name[ARTNET_LONG_NAME_SIZE];
    struct node_port port[DMX_NUM_PORTS];
    struct {
        uint8_t ip[4];
        uint8_t ports;           // one bit per port; 0 = unused
        uint32_t due_ms;
    } reply[NODE_MAX_REPLIES];
    unsigned replies_sent;
};

// Universes 1 to 5, default names and settings. Calls nothing in io.
void node_init(struct node *n, const struct node_io *io, const uint8_t mac[6]);

// Until there is an address (not 0.0.0.0), polls go unanswered.
void node_set_address(struct node *n, const uint8_t ip[4], bool dhcp);

// Levels from our own software over USB, and its end.
void node_usb_levels(struct node *n, int port, const uint8_t *slots, size_t len,
                     uint32_t now_ms);
void node_usb_end(struct node *n, int port);

// --- Settings ---

void node_set_universe(struct node *n, int port, uint16_t universe);
void node_set_accept(struct node *n, int port, enum node_accept accept);

// What a port does on signal loss.
void node_set_loss(struct node *n, int port, enum signal_loss_mode mode, uint32_t fade_ms);

// --- Ethernet ---

// A UDP packet came in on the Art-Net or sACN port. buf needs no checks first.
void node_artnet(struct node *n, const uint8_t from[4], const uint8_t *buf, size_t len,
                 uint32_t now_ms);
void node_sacn(struct node *n, const uint8_t *buf, size_t len, uint32_t now_ms);

// Call often: sends answers that are due.
void node_tick(struct node *n, uint32_t now_ms);

// The fixed address Art-Net gives a device without DHCP: 2.x.y.z, mask 255.0.0.0.
void node_fallback_ip(const uint8_t mac[6], uint8_t ip[4]);

#endif
