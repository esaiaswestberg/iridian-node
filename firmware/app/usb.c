#include "usb.h"

#include <string.h>

#include "pico/unique_id.h"
#include "tusb.h"

// As in docs/usb-protocol.md. The IDs are a placeholder: Raspberry Pi's.
#define USB_VID 0x2E8A
#define USB_PID 0x0009
#define LINK_SUBCLASS 0x49
#define LINK_PROTOCOL 0x01

enum { ITF_CDC, ITF_CDC_DATA, ITF_LINK, NUM_ITF };
enum { EP_CDC_NOTIFY = 0x81, EP_CDC_OUT = 0x02, EP_CDC_IN = 0x82, EP_LINK_OUT = 0x03, EP_LINK_IN = 0x83 };
enum { STR_LANGUAGE, STR_MANUFACTURER, STR_PRODUCT, STR_SERIAL, STR_CDC, STR_LINK, NUM_STR };

static struct usb_link *the_link;

// --- What the computer is told about the device ---

static const tusb_desc_device_t device_descriptor = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    // These three values are required for the serial port's interface pair.
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_VID,
    .idProduct = USB_PID,
    .bcdDevice = 0x0100,
    .iManufacturer = STR_MANUFACTURER,
    .iProduct = STR_PRODUCT,
    .iSerialNumber = STR_SERIAL,
    .bNumConfigurations = 1,
};

#define CONFIG_LENGTH (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + TUD_VENDOR_DESC_LEN)

static const uint8_t config_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, NUM_ITF, 0, CONFIG_LENGTH, 0, 500),
    TUD_CDC_DESCRIPTOR(ITF_CDC, STR_CDC, EP_CDC_NOTIFY, 8, EP_CDC_OUT, EP_CDC_IN, 64),
    // TUD_VENDOR_DESCRIPTOR, but with our own subclass and protocol.
    9, TUSB_DESC_INTERFACE, ITF_LINK, 0, 2, TUSB_CLASS_VENDOR_SPECIFIC,
        LINK_SUBCLASS, LINK_PROTOCOL, STR_LINK,
    7, TUSB_DESC_ENDPOINT, EP_LINK_OUT, TUSB_XFER_BULK, U16_TO_U8S_LE(64), 0,
    7, TUSB_DESC_ENDPOINT, EP_LINK_IN, TUSB_XFER_BULK, U16_TO_U8S_LE(64), 0,
};
_Static_assert(sizeof config_descriptor == CONFIG_LENGTH, "wrong length");

const uint8_t *tud_descriptor_device_cb(void) { return (const uint8_t *)&device_descriptor; }

const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return config_descriptor;
}

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t language) {
    (void)language;
    static const char *const strings[NUM_STR] = {
        [STR_MANUFACTURER] = "Iridian",
        [STR_PRODUCT] = "Iridian Node",
        [STR_CDC] = "Iridian Node console",
        [STR_LINK] = "Iridian Node link",
    };
    static uint16_t d[32];   // header, then UTF-16
    char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
    size_t n = 0;
    if (index == STR_LANGUAGE) {
        d[++n] = 0x0409;   // English
    } else {
        const char *s = index < NUM_STR ? strings[index] : NULL;
        if (index == STR_SERIAL) {
            pico_get_unique_board_id_string(serial, sizeof serial);
            s = serial;
        }
        if (!s) return NULL;
        while (s[n] && n + 1 < TU_ARRAY_SIZE(d)) {
            d[n + 1] = (uint8_t)s[n];
            n++;
        }
    }
    d[0] = (uint16_t)(TUSB_DESC_STRING << 8 | (2 + 2 * n));
    return d;
}

// --- The link ---

// A computer has connected: what an earlier one left half sent is void.
void tud_mount_cb(void) { usb_link_reset(the_link); }

void usb_send(const uint8_t *buf, size_t len) {
    if (tud_vendor_write_available() < len) return;
    tud_vendor_write(buf, (uint32_t)len);
    tud_vendor_write_flush();
}

void usb_init(struct usb_link *link) {
    the_link = link;
    tusb_init();
}

// The computer's USB port can stop talking to the board without telling it:
// plugging a DMX cable into an XLR was seen to do this (an electrical
// disturbance; the computer's port goes quiet and the board sees a suspended
// bus that never resumes). If the bus stays suspended, drop off the bus and
// come back once, which makes the computer set the board up again. Only once
// per suspend, so a sleeping computer is not disturbed again and again.
#define SUSPEND_RECONNECT_MS 1500
#define OFF_BUS_MS 500
static uint32_t reconnects;

static void recover(uint32_t now_ms) {
    static enum { ACTIVE, SUSPENDED, OFF_BUS, TRIED } state;
    static uint32_t since;
    if (state == OFF_BUS) {
        if (now_ms - since < OFF_BUS_MS) return;
        tud_connect();
        state = TRIED;
    } else if (!tud_suspended()) {
        state = ACTIVE;
    } else if (state == ACTIVE) {
        state = SUSPENDED;
        since = now_ms;
    } else if (state == SUSPENDED && now_ms - since >= SUSPEND_RECONNECT_MS) {
        reconnects++;
        tud_disconnect();
        state = OFF_BUS;
        since = now_ms;
    }
}

uint32_t usb_reconnects(void) { return reconnects; }

void usb_poll(uint32_t now_ms) {
    tud_task();
    recover(now_ms);
    // Before this, TinyUSB would take the read for one on endpoint 0, which the
    // computer is using to find out what the device is.
    if (!tud_vendor_mounted()) return;
    uint8_t buf[512];
    uint32_t n = tud_vendor_read(buf, sizeof buf);
    if (n > 0) usb_link_receive(the_link, buf, n, now_ms);
}
