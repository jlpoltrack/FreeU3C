/* The pad's one Bluetooth link. Each pad has its own bt.c, as the radios have nothing in common. */
#ifndef BT_H
#define BT_H

#include <stdbool.h>
#include <stdint.h>

#include "mode.h"
#include "pad_config.h" /* BT_PAIRING_SIZE */

/* The web page knows these numbers (live.h). */
typedef enum {
    BT_SETUP,        /* starting */
    BT_VISIBLE,      /* waiting for a host to pair */
    BT_RECONNECTING, /* calling the stored host */
    BT_CONNECTED,
    BT_FAILED /* the radio stopped answering: start it again */
} bt_state_t;

/* Starts with a freshly started radio. c->address must be set. pairing is NULL to pair with a new host. */
bool bt_start(const mode_config_t *c, const uint8_t *pairing, uint32_t now_ms) __attribute__((warn_unused_result));

/* Handles events and sends whatever is due. Call it every tick. */
void bt_task(mode_config_t *c, const pad_state_t *s);

/* Hides the pad and disconnects. The host may take a moment to notice. */
void bt_stop(void);

/* Call it every tick after bt_stop, until the next bt_start: some radios have to be kept going. */
void bt_idle(void);

/* Valid after bt_start. */
bt_state_t bt_state(void) __attribute__((warn_unused_result));

/* True if the pairing changed since the last call: then writes the BT_PAIRING_SIZE bytes to save, 0xFF if there is
 * none any more. */
bool bt_take_pairing(uint8_t *out) __attribute__((warn_unused_result));

#endif
