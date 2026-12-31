/* Per-unit data in the chip: the Bluetooth address, and the factory's stick calibration. Read only. Each pad has its own identity.c. */
#ifndef IDENTITY_H
#define IDENTITY_H

#include <stdbool.h>
#include <stdint.h>

#include "mode.h"
#include "sticks.h"

/* Each mode gets its own address for each paired device, as a host must see each mode as another pad. */
void identity_address(pad_mode_t mode, uint8_t device, uint8_t out[6]);

/* False if the pad has no readable factory calibration. */
bool identity_stick_cal(uint16_t cal[STICK_AXES][3]) __attribute__((warn_unused_result));

#endif
