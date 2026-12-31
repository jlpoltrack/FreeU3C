/* Joins the common code to the radio core. The work is in bt_link.c, which is tested on the host. */
#include "bt.h"

#include <stddef.h>

#include "bt_link.h"
#include "bytes.h"
#include "p10.h"
#include "radio_core.h"

static bt_link_t link;

bool bt_start(const mode_config_t *c, const uint8_t *pairing, uint32_t now_ms) {
    return bt_link_start(&link, c, radio_window(), pairing, now_ms);
}

void bt_task(mode_config_t *c, const pad_state_t *s) {
    bt_link_task(&link, c, s);
    radio_events_taken();
}

void bt_stop(void) {
    bt_link_stop(&link);
}

void bt_idle(void) { /* the radio core needs nothing */
}

bt_state_t bt_state(void) {
    return link.state;
}

bool bt_take_pairing(uint8_t *out) {
    if (!P10_ASSERT(out != NULL) || !link.pairing_changed) return false;
    link.pairing_changed = false;
    if (link.has_pairing) copy_bytes(out, link.pairing, BT_PAIRING_SIZE);
    else fill_bytes(out, 0xFF, BT_PAIRING_SIZE);
    return true;
}
