/* The pad's link to its 2.4 GHz adapter, behind bt.h (wireless.c). The functions do what those of the same name there do. */
#ifndef DONGLE_LINK_H
#define DONGLE_LINK_H

#include "bt.h"

bool dongle_link_start(const mode_config_t *c, const uint8_t *pairing) __attribute__((warn_unused_result));
void dongle_link_task(mode_config_t *c, const pad_state_t *s);
void dongle_link_stop(void);
bt_state_t dongle_link_state(void) __attribute__((warn_unused_result));
bool dongle_link_take_pairing(uint8_t *out) __attribute__((warn_unused_result));

#endif
