/* I2C to the motion sensor. Each pad has its own i2c.c. A transfer must end by itself, answered or not. */
#ifndef I2C_H
#define I2C_H

#include <stdbool.h>
#include <stdint.h>

/* What a read leaves where nothing arrived. A device that doesn't answer gives this or FF: nothing else shows it. */
#define I2C_UNTOUCHED 0xA5U
#define I2C_READ_MAX 16U /* bytes in one read */

/* Slow from now on, for search and set-up. Also frees a held data line. */
void i2c_init(void);

/* About 50, 190 and 364 kHz, as the stock app has them. It takes samples from the 3C's sensor at the middle one. */
typedef enum { I2C_SEARCH, I2C_SAMPLES, I2C_FASTEST } i2c_speed_t;
void i2c_speed(i2c_speed_t speed);

/* For a device that answers nothing: twice I3C's pattern to leave a data mode and be reset. Plain I2C devices see an empty transfer. */
void i2c_rescue(void);

/* The two lines at rest: bit 0 data, bit 1 clock. 3 is right; else something holds the bus. */
uint32_t i2c_lines(void) __attribute__((warn_unused_result));

/* True = the transfer ended. That says nothing about an answer. */
bool i2c_write(uint8_t device, uint8_t reg, uint8_t value) __attribute__((warn_unused_result));
bool i2c_read(uint8_t device, uint8_t reg, uint8_t *out, uint32_t len) __attribute__((warn_unused_result));

/* A read without waiting: begin starts it, end waits for the rest and gives the bytes. False = none begun, or it failed. */
void i2c_read_begin(uint8_t device, uint8_t reg, uint32_t len);
bool i2c_read_end(uint8_t *out, uint32_t len) __attribute__((warn_unused_result));

#endif
