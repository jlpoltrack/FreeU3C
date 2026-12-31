/* Motion sensor. The stock app supports five types; which one the 3C has is unknown, so all are here. */
#ifndef IMU_H
#define IMU_H

#include <stdbool.h>
#include <stdint.h>

#include "mode.h"

typedef enum { IMU_LOOKING, IMU_SETTING_UP, IMU_READY } imu_state_t;

typedef struct {
    imu_state_t state;
    uint8_t type;   /* index in the sensor table */
    uint8_t probe;  /* of the search */
    uint8_t device; /* I2C address */
    uint8_t seen;   /* in the last search: bit n = probe n read something; bits 6 and 7 = i2c_lines. Bit 5 with bit 4: found after i2c_rescue */
    uint8_t id;     /* what register 0x72 gave: 0x86 for the 3C's part, FF or I2C_UNTOUCHED if it is silent */
    uint8_t other;  /* an address that answered when no probe did, or 0. Shown in place of id */
    uint8_t step;   /* of the set-up */
    uint32_t next_ms;
    int32_t sum[3]; /* resting offset of the gyro: found while the pad lies still */
    int16_t low[6], high[6]; /* gyro, then accelerometer */
    int16_t bias[3];
    uint8_t doubts;          /* times in a row that the offset looked very different */
    bool found;
    bool rescued; /* i2c_rescue was needed */
    bool begun; /* a sample is on its way */
    uint16_t samples;
    uint16_t silent;         /* reads in a row without a sample */
} imu_t;

/* Starts from nothing with a zeroed imu_t. */
void imu_init(imu_t *u, uint32_t now_ms);

/* Finds and sets up the sensor, one short step per call (at most about 1 ms). */
void imu_task(imu_t *u, uint32_t now_ms);

/* Asks for a sample, for the next imu_read. */
void imu_begin(imu_t *u);

/* Waits 0.7 ms, or not at all if imu_begin was called a millisecond before. Leaves *out alone if there is no sensor or it does not answer. */
void imu_read(imu_t *u, motion_t *out);

/* The sensor's own thermometer, unscaled: web/live.js has the formulas. Without one, or without a sensor:
 * what the search saw, "id" << 8 | "seen". */
int16_t imu_temperature(const imu_t *u) __attribute__((warn_unused_result));

#endif
