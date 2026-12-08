#include "test.h"
#include "usb_link.h"

static struct node node;
static struct usb_link link_;
static uint32_t now;
static bool ethernet;
static int boots;

static struct { int count, terminated; uint8_t first; size_t len; struct signal_loss_config loss; uint16_t universe; } port[DMX_NUM_PORTS];

static void n_send(const uint8_t ip[4], const uint8_t *b, size_t l) { (void)ip; (void)b; (void)l; }
static void n_levels(int p, const uint8_t *s, size_t len, uint32_t at) {
    CHECK_EQ(at, now);
    port[p].count++;
    port[p].len = len;
    port[p].first = len ? s[0] : 0;
}
static void n_terminated(int p) { port[p].terminated++; }
static void n_loss(int p, struct signal_loss_config c) { port[p].loss = c; }
static void n_universe(int p, uint16_t u) { port[p].universe = u; }
static uint32_t n_random(void) { return 0; }
static const struct node_io nio = {n_send, n_levels, n_terminated, n_loss, n_universe, n_random};

// The last answer, taken apart and checked.
static struct { int count; uint8_t type, port; uint16_t token; size_t len; uint8_t payload[512]; } got;

static void u_send(const uint8_t *b, size_t len) {
    CHECK(len >= 10);
    CHECK(b[0] == 'I' && b[1] == 'N');
    got.count++;
    got.type = b[2];
    got.port = b[3];
    got.token = (uint16_t)(b[4] | b[5] << 8);
    got.len = (size_t)(b[6] | b[7] << 8);
    CHECK_EQ(len, got.len + 10);
    memcpy(got.payload, b + 8, got.len);
    CHECK_EQ(usb_link_crc(b, len - 2), b[len - 2] | b[len - 1] << 8);
}
static void u_status(struct usb_link_status *s) {
    memset(s, 0, sizeof *s);
    s->poe = true;
    s->offer = USB_OFFER_1A5;
    s->ports_allowed = 4;
    for (int p = 0; p < 4; p++) s->port[p] = (struct dmx_output_status){true, p != 2, SIGNAL_LIVE, 0x01020304u + (uint32_t)p, 7};
}
static bool u_ethernet(void) { return ethernet; }
static void u_boot(void) { boots++; }
static const struct usb_link_io uio = {u_send, u_status, u_ethernet, u_boot};

static const uint8_t MAC[6] = {0, 4, 0xA3, 1, 2, 3};

static void begin(void) {
    memset(port, 0, sizeof port);
    memset(&got, 0, sizeof got);
    now = 10000;
    ethernet = false;
    boots = 0;
    node_init(&node, &nio, MAC);
    usb_link_init(&link_, &uio, &node);
}

static size_t make(uint8_t *b, uint8_t type, uint8_t p, const void *payload, size_t len) {
    b[0] = 'I'; b[1] = 'N'; b[2] = type; b[3] = p; b[4] = 0xCD; b[5] = 0xAB;
    b[6] = (uint8_t)len; b[7] = (uint8_t)(len >> 8);
    if (len) memcpy(b + 8, payload, len);
    uint16_t crc = usb_link_crc(b, 8 + len);
    b[8 + len] = (uint8_t)crc; b[9 + len] = (uint8_t)(crc >> 8);
    return len + 10;
}

static void send(uint8_t type, uint8_t p, const void *payload, size_t len) {
    uint8_t b[1024];
    usb_link_receive(&link_, b, make(b, type, p, payload, len), now);
}

static void levels(uint8_t p, uint8_t value, size_t len) {
    uint8_t slots[512];
    memset(slots, value, sizeof slots);
    send(USB_LINK_LEVELS, p, slots, len);
}

static void is_error(uint8_t code, uint8_t type) {
    CHECK_EQ(got.type, USB_LINK_ERROR);
    CHECK_EQ(got.payload[0], code);
    CHECK_EQ(got.payload[1], type);
    got.type = 0;
}

static void crc(void) { CHECK_EQ(usb_link_crc((const uint8_t *)"123456789", 9), 0x29B1); }

static void example_in_the_document(void) {
    begin();
    const uint8_t b[] = {0x49, 0x4e, 0x02, 0x02, 0x34, 0x12, 0x03, 0x00, 0xff, 0x80, 0x00, 0x94, 0xdb};
    usb_link_receive(&link_, b, sizeof b, now);
    CHECK_EQ(port[1].count, 1);
    CHECK_EQ(port[1].len, 3);
    CHECK_EQ(port[1].first, 255);
}

static void hello(void) {
    begin();
    send(USB_LINK_HELLO, 0, NULL, 0);
    CHECK_EQ(got.type, USB_LINK_INFO);
    CHECK_EQ(got.token, 0xABCD);
    CHECK_EQ(got.len, 10);
    CHECK_EQ(got.payload[0], 1);
    CHECK_EQ(got.payload[1], 5);
    CHECK(memcmp(got.payload + 4, MAC, 6) == 0);
}

static void levels_reach_their_port(void) {
    begin();
    for (uint8_t p = 1; p <= 5; p++) levels(p, 10 + p, 512);
    for (int p = 0; p < 5; p++) {
        CHECK_EQ(port[p].count, 1);
        CHECK_EQ(port[p].first, 11 + p);
        CHECK_EQ(port[p].len, 512);
        CHECK_EQ(port[p].loss.timeout_ms, 2500);
    }
    levels(1, 0, 0);
    CHECK_EQ(port[0].len, 0);
    CHECK_EQ(got.count, 0);   // no answers
    levels(0, 1, 5); is_error(2, USB_LINK_LEVELS);
    levels(6, 1, 5); is_error(2, USB_LINK_LEVELS);
}

static void not_in_ethernet_mode(void) {
    begin();
    ethernet = true;
    levels(1, 1, 5); is_error(3, USB_LINK_LEVELS);
    send(USB_LINK_END, 0, NULL, 0); is_error(3, USB_LINK_END);
    CHECK_EQ(port[0].count, 0);
    send(USB_LINK_HELLO, 0, NULL, 0); CHECK_EQ(got.type, USB_LINK_INFO);
    send(USB_LINK_GET_STATUS, 0, NULL, 0); CHECK_EQ(got.type, USB_LINK_STATUS);
}

static void usb_wins_over_old_ethernet(void) {
    begin();
    uint8_t data[512] = {77}, b[ARTNET_DMX_MAX_SIZE];
    struct artnet_dmx d = {0, 0, 1, 512, data};
    size_t len = artnet_build_dmx(&d, b, sizeof b);
    node_artnet(&node, (const uint8_t[4]){1, 2, 3, 4}, b, len, now);
    CHECK_EQ(port[0].first, 77);
    levels(1, 5, 512);
    CHECK_EQ(port[0].first, 5);
    now += 2499; node_artnet(&node, (const uint8_t[4]){1, 2, 3, 4}, b, len, now);
    CHECK_EQ(port[0].first, 5);
    now += 1; node_artnet(&node, (const uint8_t[4]){1, 2, 3, 4}, b, len, now);
    CHECK_EQ(port[0].first, 77);
    CHECK_EQ(port[0].loss.timeout_ms, 10000);
}

static void end(void) {
    begin();
    for (uint8_t p = 1; p <= 4; p++) levels(p, 1, 512);
    send(USB_LINK_END, 2, NULL, 0);
    CHECK_EQ(port[0].terminated, 0);
    CHECK_EQ(port[1].terminated, 1);
    send(USB_LINK_END, 0, NULL, 0);
    CHECK_EQ(port[0].terminated, 1);
    CHECK_EQ(port[1].terminated, 1);   // already ended
    CHECK_EQ(port[3].terminated, 1);
    CHECK_EQ(port[4].terminated, 0);   // never began
}

static void status(void) {
    begin();
    send(USB_LINK_GET_STATUS, 0, NULL, 0);
    CHECK_EQ(got.len, 54);
    const uint8_t start[] = {0, 1, 1, 4, 3, 1, 4, 3, 2, 1, 7, 0, 0, 0};
    CHECK(memcmp(got.payload, start, sizeof start) == 0);
    CHECK_EQ(got.payload[4 + 20], 1);   // port 3: on, not sending
    CHECK_EQ(got.payload[4 + 40], 0);   // port 5: off
}

static void port_settings(void) {
    begin();
    const uint8_t set[8] = {0x23, 0x01, 2, 1, 0xE8, 0x03, 0, 0};
    send(USB_LINK_SET_PORT, 3, set, 8);
    CHECK_EQ(got.type, USB_LINK_OK);
    CHECK_EQ(got.port, 3);
    CHECK_EQ(port[2].universe, 0x123);
    CHECK_EQ(port[2].loss.mode, SIGNAL_LOSS_FADE);
    CHECK_EQ(port[2].loss.fade_ms, 1000);
    CHECK_EQ(node.port[2].accept, NODE_ACCEPT_SACN);
    send(USB_LINK_GET_PORT, 3, NULL, 0);
    CHECK_EQ(got.type, USB_LINK_PORT);
    CHECK_EQ(got.len, 8);
    CHECK(memcmp(got.payload, set, 8) == 0);

    static const struct { int at; uint8_t value; } bad[] = {{1, 0x80}, {2, 3}, {3, 3}, {6, 1}};
    for (int i = 0; i < 4; i++) {
        uint8_t b[8];
        memcpy(b, set, 8);
        b[0] = 9;
        b[bad[i].at] = bad[i].value;
        send(USB_LINK_SET_PORT, 3, b, 8);
        is_error(2, USB_LINK_SET_PORT);
    }
    CHECK_EQ(node.port[2].universe, 0x123);   // nothing changed
    send(USB_LINK_SET_PORT, 3, set, 7); is_error(2, USB_LINK_SET_PORT);
    send(USB_LINK_GET_PORT, 0, NULL, 0); is_error(2, USB_LINK_GET_PORT);
}

static void changing_settings_does_not_interrupt_usb(void) {
    begin();
    levels(1, 1, 512);
    const uint8_t set[8] = {9, 0, 1, 2};
    send(USB_LINK_SET_PORT, 1, set, 8);
    CHECK_EQ(port[0].loss.timeout_ms, 2500);
    CHECK_EQ(port[0].loss.mode, SIGNAL_LOSS_STOP);
    send(USB_LINK_END, 1, NULL, 0);
    CHECK_EQ(port[0].terminated, 1);
}

static void boot(void) {
    begin();
    send(USB_LINK_BOOT, 0, "BOOM", 4); is_error(2, USB_LINK_BOOT);
    send(USB_LINK_BOOT, 0, NULL, 0); is_error(2, USB_LINK_BOOT);
    CHECK_EQ(boots, 0);
    send(USB_LINK_BOOT, 0, "BOOT", 4);
    CHECK_EQ(boots, 1);
}

static void unknown(void) {
    begin();
    send(0x00, 0, NULL, 0); is_error(1, 0);
    send(0x10, 1, "abc", 3); is_error(1, 0x10);
}

static void wrong_length(void) {
    for (uint8_t universe = 0; universe < 20; universe++) {
        begin();
        const uint8_t set[9] = {universe, 0, 1, 2};
        send(USB_LINK_SET_PORT, 1, set, 4); is_error(2, USB_LINK_SET_PORT);
        send(USB_LINK_SET_PORT, 1, set, 9); is_error(2, USB_LINK_SET_PORT);
    }
    send(USB_LINK_HELLO, 0, "x", 1); is_error(2, USB_LINK_HELLO);
}

// Both in one packet: the message must not be thrown out with the rubbish.
static void message_after_rubbish(void) {
    begin();
    uint8_t b[64] = {1, 2, 3, 'I', 'I', 'N', 0xFF}, slots[4] = {42};
    size_t len = 3 + make(b + 3, USB_LINK_LEVELS, 1, slots, sizeof slots);
    usb_link_receive(&link_, b, len, now);
    CHECK_EQ(port[0].count, 1);
    CHECK_EQ(port[0].first, 42);
}

static void any_split(void) {
    uint8_t stream[8000];
    size_t total = 0;
    uint8_t slots[512];
    memset(slots, 'I', sizeof slots);   // looks like the start of a message
    for (uint8_t i = 0; i < 12; i++)
        total += make(stream + total, USB_LINK_LEVELS, i % 5 + 1, slots, (size_t)i * 46 + 6);
    for (size_t piece = 1; piece < 1200; piece += piece < 70 ? 1 : 61) {
        begin();
        for (size_t at = 0; at < total; at += piece) {
            size_t n = total - at < piece ? total - at : piece;
            uint8_t *p = test_exact_copy(stream + at, n);
            usb_link_receive(&link_, p, n, now);
            free(p);
        }
        CHECK_EQ(port[0].count + port[1].count + port[2].count + port[3].count + port[4].count, 12);
        CHECK_EQ(port[1].len, 512);
        CHECK_EQ(link_.bad_bytes, 0);
    }
}

static void damage_never_reaches_the_lights(void) {
    uint8_t b[64], slots[20] = {1, 2, 3};
    size_t len = make(b, USB_LINK_LEVELS, 1, slots, sizeof slots);
    for (size_t i = 0; i < len; i++)
        for (int bit = 0; bit < 8; bit++) {
            begin();
            b[i] ^= (uint8_t)(1 << bit);
            usb_link_receive(&link_, b, len, now);
            b[i] ^= (uint8_t)(1 << bit);
            CHECK_EQ(port[0].count, 0);
            now += USB_LINK_STALE_MS;
            levels(2, 9, 512);          // and the next message gets through
            CHECK_EQ(port[1].count, 1);
        }
}

// A program dies part-way through a message and another starts.
static void half_a_message(void) {
    uint8_t b[600], slots[512];
    memset(slots, 200, sizeof slots);
    size_t len = make(b, USB_LINK_LEVELS, 1, slots, 512);
    for (size_t cut = 1; cut < len; cut += 13) {
        begin();
        usb_link_receive(&link_, b, cut, now);
        now += 10;
        for (int i = 0; i < 4; i++) levels(1, 5, 300);   // at once
        CHECK(port[0].count >= 2);
        CHECK_EQ(port[0].first, 5);
        CHECK_EQ(port[0].len, 300);

        begin();
        usb_link_receive(&link_, b, cut, now);
        now += USB_LINK_STALE_MS;
        levels(1, 5, 300);                               // a little later
        CHECK_EQ(port[0].count, 1);

        begin();
        usb_link_receive(&link_, b, cut, now);
        usb_link_reset(&link_);
        levels(1, 5, 300);                               // after a reconnection
        CHECK_EQ(port[0].count, 1);
    }
}

static void rubbish_is_safe(void) {
    begin();
    for (int i = 0; i < 3000; i++) {
        size_t n = test_random() % 700;
        uint8_t *p = malloc(n + 1);
        for (size_t j = 0; j < n; j++) p[j] = test_random() % 8 ? (uint8_t)test_random() : "IN"[j % 2];
        usb_link_receive(&link_, p, n, now);
        free(p);
    }
    CHECK_EQ(boots, 0);
    now += USB_LINK_STALE_MS;
    levels(2, 9, 512);
    CHECK_EQ(port[1].first, 9);
}

int main(void) {
    RUN(crc);
    RUN(example_in_the_document);
    RUN(hello);
    RUN(levels_reach_their_port);
    RUN(not_in_ethernet_mode);
    RUN(usb_wins_over_old_ethernet);
    RUN(end);
    RUN(status);
    RUN(port_settings);
    RUN(changing_settings_does_not_interrupt_usb);
    RUN(boot);
    RUN(unknown);
    RUN(wrong_length);
    RUN(message_after_rubbish);
    RUN(any_split);
    RUN(damage_never_reaches_the_lights);
    RUN(half_a_message);
    RUN(rubbish_is_safe);
    return TEST_RESULT();
}
