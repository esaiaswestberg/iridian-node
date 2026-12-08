// The link to our own software over USB. docs/usb-protocol.md describes the
// messages. Plain logic; the caller moves the bytes.
#ifndef USB_LINK_H
#define USB_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dmx_output.h"
#include "node.h"
#include "power_budget.h"

#define USB_LINK_VERSION     1
#define USB_LINK_HEADER_SIZE 8
#define USB_LINK_MAX_PAYLOAD 512
#define USB_LINK_MAX_MESSAGE (USB_LINK_HEADER_SIZE + USB_LINK_MAX_PAYLOAD + 2)

// Half a message is forgotten after this long without more of it.
#define USB_LINK_STALE_MS 250u

enum usb_link_type {
    USB_LINK_HELLO      = 0x01,
    USB_LINK_LEVELS     = 0x02,
    USB_LINK_END        = 0x03,
    USB_LINK_GET_STATUS = 0x04,
    USB_LINK_GET_PORT   = 0x05,
    USB_LINK_SET_PORT   = 0x06,
    USB_LINK_BOOT       = 0x07,
    USB_LINK_OK         = 0x80,
    USB_LINK_INFO       = 0x81,
    USB_LINK_STATUS     = 0x84,
    USB_LINK_PORT       = 0x85,
    USB_LINK_ERROR      = 0xFF,
};

enum usb_link_error {
    USB_LINK_ERR_TYPE  = 1,
    USB_LINK_ERR_VALUE = 2,
    USB_LINK_ERR_MODE  = 3,
};

struct usb_link_status {
    bool ethernet_mode;
    bool poe;
    enum usb_offer offer;
    int ports_allowed;
    struct dmx_output_status port[DMX_NUM_PORTS];
};

struct usb_link_io {
    // Sends a whole message, or drops it if there is no room.
    void (*send)(const uint8_t *buf, size_t len);
    void (*status)(struct usb_link_status *s);
    bool (*ethernet_mode)(void);
    void (*boot)(void);
};

struct usb_link {
    const struct usb_link_io *io;
    struct node *node;
    uint8_t buf[USB_LINK_MAX_MESSAGE];
    size_t len;
    uint32_t last_ms;
    uint32_t bad_bytes;   // skipped while looking for a message
};

void usb_link_init(struct usb_link *l, const struct usb_link_io *io, struct node *node);

// Bytes came in, in pieces of any size.
void usb_link_receive(struct usb_link *l, const uint8_t *data, size_t len, uint32_t now_ms);

// The computer went away.
void usb_link_reset(struct usb_link *l);

uint16_t usb_link_crc(const uint8_t *data, size_t len);

#endif
