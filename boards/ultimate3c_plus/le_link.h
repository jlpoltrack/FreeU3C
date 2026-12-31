/* The pad's Bluetooth LE link, behind bt.h (wireless.c). The functions do what those of the same name there do. */
#ifndef LE_LINK_H
#define LE_LINK_H

#include "bt.h"

bool le_link_start(const mode_config_t *c, const uint8_t *pairing, uint32_t now_ms) __attribute__((warn_unused_result));
void le_link_task(mode_config_t *c, const pad_state_t *s);
void le_link_stop(void);
void le_link_idle(void);
bt_state_t le_link_state(void) __attribute__((warn_unused_result));
bool le_link_take_pairing(uint8_t *out) __attribute__((warn_unused_result));

#endif
