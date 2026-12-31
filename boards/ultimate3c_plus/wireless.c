/* bt.h for this pad: Bluetooth LE or its own adapter. WCH's library does either, but only one of them until a reset. */
#include <stddef.h>

#include "dongle_link.h"
#include "le_link.h"
#include "p10.h"
#include "pins.h"
#include "radio.h"

static pad_link_t link = LINK_LE;

pad_link_t radio_link(void) {
    return board_switch() == SWITCH_24G ? LINK_24G : LINK_LE;
}

bool bt_start(const mode_config_t *c, const uint8_t *pairing, uint32_t now_ms) {
    if (!P10_ASSERT(c != NULL)) return false;
    link = c->link;
    return link == LINK_24G ? dongle_link_start(c, pairing) : le_link_start(c, pairing, now_ms);
}

void bt_task(mode_config_t *c, const pad_state_t *s) {
    if (link == LINK_24G) dongle_link_task(c, s);
    else le_link_task(c, s);
}

void bt_stop(void) {
    if (link == LINK_24G) dongle_link_stop();
    else le_link_stop();
}

void bt_idle(void) {
    if (link != LINK_24G) le_link_idle();
}

bt_state_t bt_state(void) {
    return link == LINK_24G ? dongle_link_state() : le_link_state();
}

bool bt_take_pairing(uint8_t *out) {
    return link == LINK_24G ? dongle_link_take_pairing(out) : le_link_take_pairing(out);
}
