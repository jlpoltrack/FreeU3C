/* Bluetooth HID link: drives the radio core through its command rings (docs/analysis/radio.md). It works
 * on any memory window and gets the time as an argument, so it is tested on the host. */
#ifndef BT_LINK_H
#define BT_LINK_H

#include <stdbool.h>
#include <stdint.h>

#include "bt.h"
#include "mode.h"
#include "radio_ring.h"

typedef struct {
    radio_ring_t rx, tx;
    bt_state_t state;
    uint8_t step;     /* start-up command being sent */
    bool waiting;     /* for the confirmation of waiting_op */
    uint8_t waiting_op;
    uint8_t refused;  /* start-up commands refused or not confirmed */
    uint8_t rejected; /* calls to the stored host that it ended at once: it may have lost the key */
    bool unsent;      /* the last report didn't fit: it goes first */
    uint32_t dropped; /* messages lost because the ring was full */
    uint32_t since_ms, sent_ms, drained_ms;
    uint32_t report_ms;               /* least time between reports, from the link's sniff interval */
    uint8_t pairing[BT_PAIRING_SIZE]; /* valid if has_pairing */
    bool has_pairing;
    bool pairing_changed; /* save pairing and has_pairing, then clear this */
} bt_link_t;

/* Starts with a freshly loaded radio core. c->address must be set. pairing is NULL to pair with a new host. */
bool bt_link_start(bt_link_t *l, const mode_config_t *c, volatile uint8_t *window, const uint8_t *pairing,
                   uint32_t now_ms) __attribute__((warn_unused_result));

/* Handles events and sends whatever is due. Call it every tick. */
void bt_link_task(bt_link_t *l, mode_config_t *c, const pad_state_t *s);

/* Queues the shutdown commands: hidden, then disconnected. */
void bt_link_stop(bt_link_t *l);

#endif
