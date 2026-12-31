/* Stick calibration and circular dead zone, in integers (the Cortex-M0 has no FPU). */
#ifndef STICK_H
#define STICK_H

#include <stdbool.h>
#include <stdint.h>

#define STICK_FULL 32767
#define STICK_MIN_TRAVEL 64U /* smallest believable distance from centre to edge, in ADC counts */

typedef struct {
    uint16_t min, centre, max; /* ADC counts */
    bool invert;
} stick_axis_cal_t;

typedef struct {
    stick_axis_cal_t x, y;
    uint16_t dead_zone; /* radius, 0..STICK_FULL-1 */
    int8_t curve;       /* percent, for stick_curve */
} stick_cal_t;

typedef struct {
    int16_t x, y;
} stick_pos_t;

/* Integer square root. */
uint32_t stick_isqrt(uint32_t v) __attribute__((warn_unused_result));

/* Response curve for v = 0..STICK_FULL: curve 0 = straight, 100 = cubic (fine near the centre), -100 = its
 * mirror image (quick near the centre). The ends stay where they are. */
int32_t stick_curve(int32_t v, int8_t curve) __attribute__((warn_unused_result));

/* Check calibration before use: stored data can be blank or corrupt. */
bool stick_cal_valid(const stick_cal_t *cal) __attribute__((warn_unused_result));

/* Centred output outside the dead zone grows from 0, so there is no jump at its edge.
 * Returns a centred stick if the calibration is not valid. */
stick_pos_t stick_apply(const stick_cal_t *cal, uint16_t raw_x, uint16_t raw_y) __attribute__((warn_unused_result));

#endif
