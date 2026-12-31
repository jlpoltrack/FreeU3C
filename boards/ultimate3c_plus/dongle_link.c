#include "dongle_link.h"

#include <stddef.h>

#include "air_pad.h"
#include "ble_radio.h"
#include "bytes.h"
#include "p10.h"
#include "soc_ch585.h"

#define CALIBRATE_MS 120000U /* as for Bluetooth */

static struct {
    bool wanted, started, failed;
    bool dead;   /* failed again after a restart: the pad goes on without it */
    bool linked; /* at the last tick */
    uint32_t id; /* of the pairing; 0 = none */
    uint32_t calibrated_ms;
    uint8_t outputs; /* the adapter's count at the last tick */
} l;

static uint32_t stored_id(const uint8_t *pairing) {
    if (pairing == NULL) return 0;
    const uint32_t id = get_u16le(pairing) | ((uint32_t)get_u16le(&pairing[2]) << 16);
    return air_id_good(id) ? id : 0U;
}

bool dongle_link_start(const mode_config_t *c, const uint8_t *pairing) {
    if (!P10_ASSERT(c != NULL && c->link == LINK_24G) || l.failed) return false;
    l.id = stored_id(pairing);
    l.wanted = true;
    l.linked = false;
    if (l.started && !l.dead) air_pad_start(l.id, ble_radio_random());
    return true;
}

static void start_radio(const mode_config_t *c, uint32_t now) {
    l.started = true;
    l.calibrated_ms = now;
    if (!ble_radio_start(c->address) || !packet_start(air_pad_event)) {
        l.failed = ble_radio_give_up();
        l.dead = !l.failed;
        return;
    }
    air_pad_start(l.id, ble_radio_random());
    soc_on_tick(air_pad_slot);
}

static void take_status(mode_config_t *c, const air_status_t *status) {
    pad_effects_t *e = &c->effects;
    if (!l.linked) {
        mode_reset_effects(c);
        l.outputs = status->outputs;
    }
    e->outputs += (uint8_t)(status->outputs - l.outputs);
    l.outputs = status->outputs;
    e->rumble_strong = status->rumble_strong;
    e->rumble_weak = status->rumble_weak;
    e->rumble_ms = status->rumble_ms;
    e->lights_set = status->lights_set;
    e->player_lights = status->player_lights;
}

void dongle_link_task(mode_config_t *c, const pad_state_t *s) {
    if (!P10_ASSERT(c != NULL && s != NULL) || !l.wanted || l.failed || l.dead) return;
    const uint32_t now = soc_millis();
    if (!l.started) {
        start_radio(c, now);
        return;
    }
    if (now - l.calibrated_ms >= CALIBRATE_MS) { /* costs a few packets */
        l.calibrated_ms = now;
        air_pad_pause(true);
        packet_calibrate();
        air_pad_pause(false);
    }
    const air_input_t input = {.mode = c->mode, .state = *s};
    air_status_t status;
    air_pad_post(&input);
    const bool linked = air_pad_status(&status) && status.awake;
    if (linked) take_status(c, &status);
    l.linked = linked;
}

void dongle_link_stop(void) {
    l.wanted = false;
    l.linked = false;
    if (l.started && !l.dead) air_pad_stop();
}

bt_state_t dongle_link_state(void) {
    if (l.failed) return BT_FAILED;
    if (!l.started || l.dead) return BT_SETUP;
    if (l.linked) return BT_CONNECTED;
    return air_pad_pairing() ? BT_VISIBLE : BT_RECONNECTING;
}

bool dongle_link_take_pairing(uint8_t *out) {
    if (!P10_ASSERT(out != NULL) || !air_pad_take_id(&l.id)) return false;
    fill_bytes(out, 0xFF, BT_PAIRING_SIZE);
    put_u32(out, l.id);
    return true;
}
