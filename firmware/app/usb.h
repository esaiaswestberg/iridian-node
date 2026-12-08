// The USB-C port: a serial console and the link to our own software.
#ifndef USB_H
#define USB_H

#include "usb_link.h"

// Call before stdio_init_all(), which needs USB running for the console.
void usb_init(struct usb_link *link);

// Call often. Messages are handled in here.
void usb_poll(uint32_t now_ms);

// For usb_link_io.
void usb_send(const uint8_t *buf, size_t len);

#endif
