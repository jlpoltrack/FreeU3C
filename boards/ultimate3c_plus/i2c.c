/* This pad has no motion sensor. */
#include "i2c.h"

void i2c_rescue(void) {
}

void i2c_speed(i2c_speed_t speed) {
    (void)speed;
}

void i2c_init(void) {
}

uint32_t i2c_lines(void) {
    return 0;
}

bool i2c_write(uint8_t device, uint8_t reg, uint8_t value) {
    (void)device;
    (void)reg;
    (void)value;
    return false;
}

/* cppcheck-suppress constParameterPointer ; the other pads write to out */
bool i2c_read(uint8_t device, uint8_t reg, uint8_t *out, uint32_t len) {
    (void)device;
    (void)reg;
    (void)out;
    (void)len;
    return false;
}

void i2c_read_begin(uint8_t device, uint8_t reg, uint32_t len) {
    (void)device;
    (void)reg;
    (void)len;
}

/* cppcheck-suppress constParameterPointer ; the other pads write to out */
bool i2c_read_end(uint8_t *out, uint32_t len) {
    (void)out;
    (void)len;
    return false;
}
