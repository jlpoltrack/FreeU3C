/* Plays the macros of the back buttons, one at a time. */
#ifndef MACRO_H
#define MACRO_H

#include <stdbool.h>
#include <stdint.h>

#include "profile.h"

typedef struct {
    uint32_t held; /* buttons at the last update */
    uint32_t step_ms;
    uint8_t button; /* 0..3: whose macro */
    uint8_t step;
    bool playing;
} macro_t;

/* Takes the buttons that are down and returns those the macro presses. Pressing a back button starts its
 * macro; pressing it again meanwhile stops it. */
uint32_t macro_update(macro_t *m, const profile_t *p, uint32_t held, uint32_t now_ms) __attribute__((warn_unused_result));

#endif
