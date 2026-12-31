/* The staged test image lights one more lamp after each step of the start, so the lamps show where it stops. Nothing in other images. */
#ifndef STAGES_H
#define STAGES_H

#include <stdint.h>

typedef enum {
    STAGE_START,
    STAGE_FLASH_READ,
    STAGE_CHIP_READ, /* one-time memory, stock calibration */
    STAGE_RADIO,
    STAGE_ADC,
    STAGE_USB, /* USB clock and block on. The first tick then shows the normal lights */
    STAGE_COUNT
} stage_t;

typedef enum { STOP_RADIO, STOP_BATTERY, STOP_HOME, STOP_IDLE } stop_t;

#ifdef SHOW_STAGES /* P10: set by the build */
void stage_done(stage_t stage);
/* About to switch off or give up: shows why for some seconds. */
void stage_stop(stop_t why);
#else
static inline void stage_done(stage_t stage) {
    (void)stage;
}
static inline void stage_stop(stop_t why) {
    (void)why;
}
#endif

#endif
