/* Applies the profile in use: mapping, turbo and macros, and the ways to change them on the pad with the
 * Star button (docs/firmware.md, "Using it"). */
#ifndef EXTRAS_H
#define EXTRAS_H

#include <stdbool.h>
#include <stdint.h>

#include "macro.h"
#include "profile.h"

typedef struct {
    macro_t macro;
    uint32_t turbo, automatic; /* each button is in one of them at most */
    uint32_t held;             /* buttons at the last update, without Star and Pair */
    uint32_t shifted;          /* held, and pressed while shift was held: they keep that layer until let go */
    uint32_t blocked;          /* just used for a set-up: not sent until let go */
    uint32_t turbo_ms;         /* when the running turbo started */
    uint8_t presses;           /* of Star, while the same buttons stay held */
    bool star;
    bool firing;               /* turbo is running */
    bool in_use;               /* turbo, a macro or a mapped back button is at work */
    bool map_changed;          /* the profile was changed here: for the owner to save, then clear */
    int8_t profile_step;       /* -1 or 1: previous or next profile wanted, for the owner to do, then clear */
} extras_t;

/* Starts with the profile's own turbo and no macro: for another profile, or after a disconnect. Buttons
 * that are held now count again once let go. */
void extras_start(extras_t *e, const profile_t *p);

/* Takes the buttons that are down and returns those to send, without Star and Pair. */
uint32_t extras_update(extras_t *e, profile_t *p, uint32_t buttons, uint32_t now_ms) __attribute__((warn_unused_result));

#endif
