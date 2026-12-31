/* The motion sensor's bus, SDA PC0 and SCL PB15. All transfers go through the chip's I2C block, set as in the stock app.
 * Pins are only driven for what it can't do: free a held bus, and i2c_rescue. docs/firmware.md, "Motion sensor's bus". */
#include "i2c.h"

#include <stddef.h>

#include "bytes.h"
#include "p10.h"
#include "soc.h"
#include "yc3121.h"

#define SDA PIN_C(0)
#define SCL PIN_B(15)
#define PAUSE_US 5U

#define BLOCK_SDA 0x3BU /* pin functions; without pull-ups, as the board has its own */
#define BLOCK_SCL 0x3AU
#define BLOCK_POLLS 16000U /* over 5 ms; 16 bytes at 50 kHz take 3.4 */

static enum { BLOCK_IDLE, BLOCK_RUNS, BLOCK_DONE } block;
static uint8_t command[3], got[I2C_READ_MAX];
static i2c_speed_t rate;
/* By i2c_speed_t: clock dividers, and hold times. */
static const uint32_t timing[][2] = {{0x7676ECECU, 0x7676U}, {0x1D1D3B3BU, 0x1D1DU}, {0x0E0E1D1DU, 0x0E0EU}};

/* Open drain: driven low, or let go. */
static void line(uint32_t pin, bool high) {
    GPIO_CONFIG(pin) = high ? GPIO_INPUT : GPIO_OUTPUT_LOW;
    soc_delay_us(PAUSE_US);
}

static bool sda_high(void) {
    return ((uint32_t)GPIO_IN(2) & 1U) != 0U;
}

uint32_t i2c_lines(void) {
    const uint32_t clock = ((uint32_t)GPIO_IN(1) >> 15) & 1U;
    return (sda_high() ? 1U : 0U) | (clock << 1);
}

/* The pins may only be used while the block doesn't. */
static void block_wait(void) {
    if (block != BLOCK_RUNS) return;
    bool done;
    P10_WAIT_UNTIL((DMA_STATUS(DMA_I2C) & DMA_STATUS_DONE) != 0U, BLOCK_POLLS, done);
    if (!done) DMA_START(DMA_I2C) = DMA_START_RESET;
    block = done ? BLOCK_DONE : BLOCK_IDLE;
}

/* Sends the first bytes of command, then reads len bytes into got. */
static void block_run(uint32_t bytes, uint32_t len) {
    GPIO_CONFIG(SDA) = BLOCK_SDA;
    GPIO_CONFIG(SCL) = BLOCK_SCL;
    I2C_TIMING = timing[rate][0];
    I2C_CTRL = timing[rate][1] | (len > 0U ? I2C_CTRL_READ : 0U);
    DMA_START(DMA_I2C) = DMA_START_RESET;
    DMA_START(DMA_I2C) = 0;
    DMA_SRC(DMA_I2C) = (uint32_t)command;
    if (len > 0U) DMA_DEST(DMA_I2C) = (uint32_t)got;
    DMA_LEN(DMA_I2C) = (bytes << 16) | len;
    __asm__ volatile("" ::: "memory"); /* the DMA reads command */
    DMA_START(DMA_I2C) = DMA_START_GO;
    block = BLOCK_RUNS;
}

void i2c_read_begin(uint8_t device, uint8_t reg, uint32_t len) {
    if (!P10_ASSERT(len > 0U && len <= sizeof(got))) return;
    block_wait();
    command[0] = (uint8_t)((uint32_t)device << 1);
    command[1] = reg;
    command[2] = (uint8_t)(((uint32_t)device << 1) | 1U);
    fill_bytes(got, I2C_UNTOUCHED, sizeof(got));
    block_run(sizeof(command), len);
}

bool i2c_read_end(uint8_t *out, uint32_t len) {
    if (!P10_ASSERT(out != NULL && len <= sizeof(got))) return false;
    block_wait();
    const bool ok = block == BLOCK_DONE;
    block = BLOCK_IDLE;
    __asm__ volatile("" ::: "memory"); /* the DMA wrote got */
    copy_bytes(out, got, len);
    return ok;
}

bool i2c_read(uint8_t device, uint8_t reg, uint8_t *out, uint32_t len) {
    i2c_read_begin(device, reg, len);
    return i2c_read_end(out, len);
}

bool i2c_write(uint8_t device, uint8_t reg, uint8_t value) {
    block_wait();
    command[0] = (uint8_t)((uint32_t)device << 1);
    command[1] = reg;
    command[2] = value;
    block_run(sizeof(command), 0);
    block_wait();
    const bool ok = block == BLOCK_DONE;
    block = BLOCK_IDLE;
    return ok;
}

void i2c_speed(i2c_speed_t speed) {
    if (!P10_ASSERT(speed <= I2C_FASTEST)) return;
    block_wait();
    rate = speed;
}

void i2c_rescue(void) {
    block_wait();
    for (uint32_t n = 0; n < 2U; n++) {
        line(SDA, true);
        line(SCL, true);
        line(SDA, false); /* start */
        line(SCL, false);
        line(SDA, true);
        for (uint32_t i = 0; i < 7U; i++) { /* 14 edges while the clock is low */
            line(SDA, false);
            line(SDA, true);
        }
        line(SCL, true);
        line(SDA, false); /* start again, and stop */
        line(SDA, true);
    }
}

void i2c_init(void) {
    block_wait();
    rate = I2C_SEARCH;
    line(SDA, true);
    line(SCL, true);
    if (!sda_high()) { /* perhaps a sensor that a reset left in the middle of a byte. No clock more than needed */
        for (uint32_t i = 0; i < 9U && !sda_high(); i++) {
            line(SCL, false);
            line(SCL, true);
        }
        line(SDA, false); /* stop */
        line(SDA, true);
    }
}
