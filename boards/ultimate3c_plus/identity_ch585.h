/* The factory's trigger calibration. Read only. */
#ifndef IDENTITY_CH585_H
#define IDENTITY_CH585_H

#include <stdint.h>

typedef struct {
    uint16_t min, max; /* fully pulled, released */
} trigger_cal_t;

/* Left, then right. The stock app's own defaults if there is no believable calibration. */
void identity_trigger_cal(trigger_cal_t cal[2]);

#endif
