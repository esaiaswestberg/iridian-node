// Runs app/dmx_out.pio in a small simulator and measures the signal it makes.
// The simulator knows only the instructions that program uses.
#include "dmx.h"
#include "test.h"

enum op { PULL, SET_PINS, SET_X, OUT_Y, OUT_PIN, JMP_X, JMP_Y, IRQ };

static struct { enum op op; int arg, delay; char target[16]; } prog[32];
static int prog_len;
static struct { char name[16]; int at; } labels[8];
static int label_count;

static void load_program(void) {
    FILE *f = fopen(FIRMWARE_DIR "/app/dmx_out.pio", "r");
    CHECK(f != NULL);
    if (!f) exit(EXIT_FAILURE);
    char line[200];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, ";\r\n")] = 0;
        char *s = line + strspn(line, " ");
        if (!*s || *s == '.') continue;
        char *colon = strchr(s, ':');
        if (colon) {
            *colon = 0;
            snprintf(labels[label_count].name, 16, "%s", s);
            labels[label_count++].at = prog_len;
            continue;
        }
        char *bracket = strchr(s, '[');
        int delay = bracket ? atoi(bracket + 1) : 0, arg = 0;
        char target[16] = "";
        enum op op;
        if (!strncmp(s, "pull block", 10)) op = PULL;
        else if (sscanf(s, "set pins, %d", &arg) == 1) op = SET_PINS;
        else if (sscanf(s, "set x, %d", &arg) == 1) op = SET_X;
        else if (!strncmp(s, "out y, 32", 9)) op = OUT_Y;
        else if (!strncmp(s, "out pins, 1", 11)) op = OUT_PIN;
        else if (sscanf(s, "jmp x-- %15s", target) == 1) op = JMP_X;
        else if (sscanf(s, "jmp y-- %15s", target) == 1) op = JMP_Y;
        else if (!strncmp(s, "irq nowait 0 rel", 16)) op = IRQ;
        else {
            printf("The simulator does not know: %s\n", s);
            exit(EXIT_FAILURE);
        }
        CHECK(delay <= 31 && arg <= 31);   // the fields are 5 bits
        prog[prog_len].op = op;
        prog[prog_len].arg = arg;
        prog[prog_len].delay = delay;
        memcpy(prog[prog_len++].target, target, 16);
    }
    fclose(f);
}

static int find(const char *name) {
    for (int i = 0; i < label_count; i++)
        if (!strcmp(labels[i].name, name)) return labels[i].at;
    printf("No label %s\n", name);
    exit(EXIT_FAILURE);
}

#define CYCLES 100000
static uint8_t pin[CYCLES];   // the line, cycle by cycle (0.5 us each)
static int irq_at;

// Runs with the given words in the FIFO. The word numbered late_word arrives
// late_cycles after it could first have been taken.
static void simulate(const uint32_t *words, int count, int late_word, int late_cycles) {
    int pc = 0, next = 0, level = 1, t = 0;
    uint32_t x = 0, y = 0, osr = 0;
    irq_at = -1;
    while (t < CYCLES) {
        int cycles = 1 + prog[pc].delay, here = pc;
        pc = (pc + 1) % prog_len;
        switch (prog[here].op) {
        case PULL:
            if (next == count) cycles = CYCLES;   // waits for ever
            else {
                if (next == late_word) cycles += late_cycles;
                osr = words[next++];
            }
            break;
        case SET_PINS: level = prog[here].arg; break;
        case SET_X:    x = (uint32_t)prog[here].arg; break;
        case OUT_Y:    y = osr; break;
        case OUT_PIN:  level = osr & 1; osr >>= 1; break;
        case JMP_X:    if (x--) pc = find(prog[here].target); break;
        case JMP_Y:    if (y--) pc = find(prog[here].target); break;
        case IRQ:      irq_at = t; break;
        }
        while (cycles-- && t < CYCLES) pin[t++] = (uint8_t)level;
    }
}

// How long the line stays the same from cycle t.
static int run_length(int t) {
    int n = 1;
    while (t + n < CYCLES && pin[t + n] == pin[t]) n++;
    return n;
}

// Reads one packet the way a receiver would: samples the middle of each bit.
// Returns the cycle just after the last stop bit.
static int check_packet(const uint8_t *data, int count) {
    struct dmx_timing timing = DMX_TIMING_DEFAULT;
    int t = run_length(0);   // idle before the break
    CHECK_EQ(pin[0], 1);
    CHECK_EQ(run_length(t), timing.break_us * 2);
    t += run_length(t);
    CHECK_EQ(run_length(t), timing.mab_us * 2);
    t += run_length(t);
    for (int i = 0; i < count; i++) {
        while (pin[t]) t++;   // the start bit
        int value = 0;
        for (int c = 0; c < 8; c++) CHECK_EQ(pin[t + c], 0);
        for (int b = 0; b < 8; b++) {
            for (int c = 1; c < 8; c++) CHECK_EQ(pin[t + 8 + b * 8 + c], pin[t + 8 + b * 8]);
            value |= pin[t + 8 + b * 8 + 4] << b;
        }
        for (int c = 0; c < 16; c++) CHECK_EQ(pin[t + 72 + c], 1);
        CHECK_EQ(value, data[i]);
        t += 88;
    }
    CHECK_EQ(run_length(t), CYCLES - t);   // idle from here on
    return t;
}

static uint8_t data[DMX_FRAME_SIZE];
static uint32_t words[DMX_FRAME_SIZE + 1];

static void fill(int count) {
    words[0] = (uint32_t)count - 1;
    for (int i = 0; i < count; i++) {
        data[i] = (uint8_t)test_random();
        words[i + 1] = data[i] * 0x01010101u;   // what an 8-bit DMA write gives
    }
}

static void timing_is_allowed(void) {
    struct dmx_timing t = DMX_TIMING_DEFAULT;
    CHECK(dmx_timing_valid(&t));
}

static void full_packet(void) {
    fill(DMX_FRAME_SIZE);
    simulate(words, DMX_FRAME_SIZE + 1, -1, 0);
    int end = check_packet(data, DMX_FRAME_SIZE);
    struct dmx_timing t = DMX_TIMING_DEFAULT;
    CHECK_EQ(end - run_length(0), dmx_frame_us(&t, 512) * 2);   // no gaps
    // "Done" comes in the last stop bit, at most 2 us early.
    CHECK(irq_at >= end - 4 && irq_at <= end + 4);
}

static void short_packets(void) {
    for (int n = 1; n <= 40; n++) {
        fill(n);
        simulate(words, n + 1, -1, 0);
        check_packet(data, n);
        CHECK(irq_at > 0);
    }
}

static void every_value(void) {
    words[0] = 255;
    for (int i = 0; i < 256; i++) words[i + 1] = data[i] = (uint8_t)i;
    simulate(words, 257, -1, 0);
    check_packet(data, 256);
}

static void late_data_waits_at_idle(void) {
    fill(20);
    simulate(words, 21, 10, 333);
    check_packet(data, 20);
}

static void not_done_until_the_last_slot(void) {
    fill(20);
    simulate(words, 15, -1, 0);
    CHECK_EQ(irq_at, -1);
    CHECK_EQ(pin[CYCLES - 1], 1);
}

int main(void) {
    load_program();
    RUN(timing_is_allowed);
    RUN(full_packet);
    RUN(short_packets);
    RUN(every_value);
    RUN(late_data_waits_at_idle);
    RUN(not_done_until_the_last_slot);
    return TEST_RESULT();
}
