/* Analog triggers behind the profile's mapping. */
#ifndef TRIGGERS_H
#define TRIGGERS_H

#include <stdint.h>

#include "pad_input.h"
#include "profile.h"

/* Buttons that count as pressed because a trigger is pulled far enough. */
uint32_t triggers_buttons(const uint8_t level[2]) __attribute__((warn_unused_result));

/* Sets out->lt and out->rt from the readings (left, right), the buttons that are down and those that are sent.
 * A trigger that is mapped to something else sends no travel; another button mapped to a trigger sends full travel. */
void triggers_apply(const profile_t *p, const uint8_t level[2], uint32_t held, uint32_t sent, pad_input_t *out);

#endif
