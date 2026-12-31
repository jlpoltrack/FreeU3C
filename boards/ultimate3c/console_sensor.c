/* Why was the motion sensor sometimes not found? Many starts in a row, counted by where they fail. The first failure of
 * each kind is examined on the spot. Registers and set-up as in src/imu.c. */
#include "console_sensor.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "console_menu.h"
#include "i2c.h"
#include "p10.h"
#include "soc.h"
#include "usb_console.h"
#include "yc3121.h"

#define SDA PIN_C(0)
#define SCL PIN_B(15)
#define DEVICE 0x68U
#define ID_REG 0x72U
#define ID 0x86U
#define DATA_REG 0x03U
#define BANK_REG 0x7FU
#define SAMPLE 12U
#define SETUP_STEPS 4U
#define ID_TRIES 5U
#define SAMPLE_MS 300U
#define SPEED_READS 500U
#define SPEED_BATCH 25U
#define CUT_CLOCKS 45U /* a whole read of one byte has 39 */


typedef struct {
    const char *name;
    bool cut;
    uint8_t wait_ms; /* after each step of the set-up; stock: 90 */
} way_t;

typedef enum { SILENT, WRONG_ID, WRITE_FAILED, NO_SAMPLE, PASSED, RESULTS } result_t;

#define ROUNDS 25U

static uint32_t noise;
static uint8_t last_id;

static uint32_t random_below(uint32_t limit) {
    noise ^= noise << 13;
    noise ^= noise >> 17;
    noise ^= noise << 5;
    return noise % limit;
}

static void pin(uint32_t which, bool high) {
    GPIO_CONFIG(which) = high ? GPIO_INPUT : GPIO_OUTPUT_LOW;
    soc_delay_us(3);
}

static void start_condition(void) {
    pin(SDA, true);
    pin(SCL, true);
    pin(SDA, false);
    pin(SCL, false);
}

/* A read that ends after some clocks, as when the pad restarts in the middle of one. */
static void cut_transfer(uint32_t clocks) {
    static const uint8_t sent[3] = {DEVICE << 1, DATA_REG, (DEVICE << 1) | 1U};
    start_condition();
    for (uint32_t n = 0; n < clocks; n++) {
        const uint32_t byte = n / 9U;
        const uint32_t bit = n % 9U;
        if (n == 18U) start_condition();
        pin(SDA, byte >= sizeof(sent) || bit == 8U || ((uint32_t)sent[byte] & (0x80U >> bit)) != 0U);
        pin(SCL, true);
        pin(SCL, false);
    }
}

static bool is_sample(const uint8_t *d) {
    const uint32_t x = d[0] | ((uint32_t)d[1] << 8);
    const bool same = d[0] == d[2] && d[1] == d[3] && d[0] == d[4] && d[1] == d[5];
    return !(same && (x == 0U || x == 0x8000U || x == 0xFFFFU));
}

static bool silent(uint8_t value) {
    return value == 0xFFU || value == I2C_UNTOUCHED;
}

static result_t find(void) {
    last_id = 0;
    for (uint32_t i = 0; i < ID_TRIES; i++) {
        if (!i2c_read(DEVICE, ID_REG, &last_id, 1)) last_id = I2C_UNTOUCHED;
        if (last_id == ID) return PASSED;
        console_wait(2);
    }
    return silent(last_id) ? SILENT : WRONG_ID;
}

/* One start. *detail: which write failed, or the ms until the first sample. */
static result_t one_round(const way_t *w, uint32_t *detail) {
    static const uint8_t step[SETUP_STEPS][2] = {{BANK_REG, 0x04}, {0x0C, 0x25}, {0x0D, 0x15}, {0x0F, 0x0F}};
    uint8_t d[SAMPLE];
    const bool reset = i2c_write(DEVICE, BANK_REG, 0x04);
    (void)reset; /* the search shows it */
    console_wait(w->wait_ms);
    if (w->cut) cut_transfer(1U + random_below(CUT_CLOCKS));
    i2c_init();
    const result_t found = find();
    if (found != PASSED) return found;
    for (uint32_t i = 0; i < SETUP_STEPS; i++) {
        *detail = i;
        if (!i2c_write(DEVICE, step[i][0], step[i][1])) return WRITE_FAILED;
        console_wait(w->wait_ms);
    }
    i2c_speed(I2C_SAMPLES);
    const uint32_t start = soc_millis();
    while (soc_millis() - start < SAMPLE_MS) {
        *detail = soc_millis() - start;
        if (i2c_read(DEVICE, DATA_REG, d, sizeof(d)) && is_sample(d)) return PASSED;
        console_wait(1);
    }
    return NO_SAMPLE;
}

static void show_reg(uint8_t device, uint8_t reg) {
    uint8_t value = 0;
    const bool ok = i2c_read(device, reg, &value, 1);
    console_text("  ");
    console_hex(device, 2);
    console_text(" register ");
    console_hex(reg, 2);
    console_text(ok ? ": " : ": the block hangs ");
    console_hex(value, 2);
    console_text("\n");
}

static void both_low(void) {
    pin(SDA, false);
    pin(SCL, false);
    console_wait(200);
    pin(SDA, true);
    pin(SCL, true);
}

static bool recovered(const char *what) {
    const bool ok = find() == PASSED;
    console_text(ok ? "  FOUND after " : "  not found after ");
    console_text(what);
    console_text("\n");
    return ok;
}

static void show_addresses(void) {
    uint32_t count = 0;
    console_text("addresses that answer, of 08 to 77:");
    for (uint32_t device = 0x08; device < 0x78U; device++) {
        uint8_t value = 0;
        console_poll();
        if (!i2c_read((uint8_t)device, 0, &value, 1) || silent(value)) continue;
        console_text(" ");
        console_hex(device, 2);
        count++;
    }
    console_text(count == 0U ? " none\n" : "\n");
}

/* Nothing here writes before the first look is printed. */
static void examine(void) {
    console_line("  lines, 3 = both high: ", i2c_lines());
    show_reg(DEVICE, 0x00);
    show_reg(DEVICE, ID_REG);
    show_reg(DEVICE, 0x75);
    show_reg(0x69, ID_REG);
    show_reg(0x6B, 0x00);
    if (recovered("nothing")) return;
    i2c_init();
    if (recovered("i2c_init")) return;
    bool sent = i2c_write(DEVICE, BANK_REG, 0x00);
    if (recovered("7F = 00")) return;
    sent = i2c_write(DEVICE, BANK_REG, 0x04) || sent;
    console_wait(90);
    if (recovered("7F = 04")) return;
    both_low();
    if (recovered("both lines low for 200 ms")) return;
    i2c_rescue();
    if (recovered("I3C's reset pattern")) return;
    console_wait(1000);
    if (!recovered("1 s of rest")) console_line("  did a write end: ", sent ? 1U : 0U);
}

static void one_way(const way_t *w) {
    static const char *const name[RESULTS] = {"no answer ", ", wrong ID ", ", write failed ", ", no sample ", ", good "};
    uint32_t count[RESULTS] = {0};
    uint32_t slowest = 0;
    console_text(w->name);
    console_text("\n");
    console_flush();
    for (uint32_t i = 0; i < ROUNDS; i++) {
        uint32_t detail = 0;
        const result_t r = one_round(w, &detail);
        count[r]++;
        if (r == PASSED) {
            if (detail > slowest) slowest = detail;
            continue;
        }
        if (count[r] > 1U) continue;
        console_text(" first failure of a kind, in round ");
        console_number(i + 1U);
        console_text(name[r]);
        console_line("; detail ", detail);
        console_text("  ID read: ");
        console_hex(last_id, 2);
        console_text("\n");
        examine();
        console_flush();
    }
    console_text(" ");
    for (uint32_t r = 0; r < (uint32_t)RESULTS; r++) {
        console_text(name[r]);
        console_number(count[r]);
    }
    console_line("; first sample after ms, at most ", slowest);
}

/* 12 bytes from the ID on, as long as a sample. */
static void speed(i2c_speed_t setting) {
    uint8_t d[SAMPLE];
    uint32_t wrong = 0;
    uint32_t took = 0;
    i2c_init();
    i2c_speed(setting);
    for (uint32_t n = 0; n < SPEED_READS; n += SPEED_BATCH) {
        const uint32_t start = soc_millis();
        for (uint32_t i = 0; i < SPEED_BATCH; i++) {
            if (!i2c_read(DEVICE, ID_REG, d, sizeof(d)) || d[0] != ID) wrong++;
        }
        took += soc_millis() - start;
        console_poll();
        if (wrong < SPEED_BATCH || n > 0U) continue;
        console_text("speed not measured: nothing answers\n");
        return;
    }
    console_text(setting == I2C_FASTEST ? "fastest" : "as in the firmware");
    console_line(": 500 long reads, wrong: ", wrong);
    console_line(" us for each: ", took * 1000U / SPEED_READS);
}

void sensor_rounds(void) {
    static const way_t ways[] = {
        {"as in the firmware", false, 90},
        {"after a transfer was cut off", true, 90},
        {"the same, set-up waits only 5 ms", true, 5},
    };
    pin(SDA, true);
    pin(SCL, true);
    console_wait(1);
    console_line("lines without our pull-ups, 3 = the board pulls both up: ", i2c_lines());
    i2c_init();
    show_addresses();
    noise = soc_millis() | 1U;
    for (uint32_t i = 0; i < sizeof(ways) / sizeof(ways[0]); i++) one_way(&ways[i]);
    speed(I2C_SAMPLES);
    speed(I2C_FASTEST);
    i2c_init();
}
