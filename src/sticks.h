/* Both sticks: calibration from the factory, from the user, or learnt while in use. */
#ifndef STICKS_H
#define STICKS_H

#include <stdbool.h>
#include <stdint.h>

#include "pad_input.h"
#include "profile.h"

#define STICK_AXES 4U /* left X, left Y, right X, right Y, as in adc.h */

typedef struct {
    uint16_t cal[STICK_AXES][3]; /* min, centre, max in adc_read units; limits: pad_config.h */
    uint32_t sum[STICK_AXES];
    uint8_t beyond[STICK_AXES]; /* samples in a row past a limit */
    uint8_t centre_samples;     /* taken so far; CENTRE_SAMPLES = centre known */
    bool learning;              /* widen the range as the sticks move */
    bool calibrating;
} sticks_t;

/* cal is NULL when there is none: the centre is then taken from the first readings (hands off the sticks). */
void sticks_init(sticks_t *s, const uint16_t cal[STICK_AXES][3]);

/* Starts a user calibration: sticks at rest first, then moved around their edges. */
void sticks_calibrate(sticks_t *s);

/* Ends it. True if the new calibration is good and in s->cal; otherwise a new centre is taken. */
bool sticks_finish(sticks_t *s) __attribute__((warn_unused_result));

/* Takes one set of readings and sets the four axes of *out. */
void sticks_update(sticks_t *s, const uint16_t raw[STICK_AXES], const profile_t *profile, pad_input_t *out);

/* Slow aiming: makes the right stick smaller, or both, while one of its buttons is held. After gyro aiming. */
void sticks_slow(const profile_t *p, uint32_t buttons, pad_input_t *in);

#endif
