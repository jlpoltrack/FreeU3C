/* Gyro aiming: turning the pad moves the right stick. For modes that send no motion themselves. */
#ifndef GYRO_AIM_H
#define GYRO_AIM_H

#include <stdbool.h>
#include <stdint.h>

#include "mode.h"
#include "profile.h"

/* buttons: those pressed on the pad, before mapping. */
bool gyro_aim_active(const profile_t *p, uint32_t buttons) __attribute__((warn_unused_result));

/* Adds the movement to the right stick, inside its circle. */
void gyro_aim_apply(const profile_t *p, const motion_t *m, pad_input_t *in);

#endif
