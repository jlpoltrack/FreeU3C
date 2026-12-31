#include "air_pad.h"

#include <stddef.h>

#include "p10.h"
#include "soc.h"

#define ANSWER_US 400U   /* from the end of a call to the end of the answer: about 200 */
#define BUSY_SLOTS 5U    /* the radio should long be done: start it again */
#define LOST_SLOTS 500U
#define TRIAL_SLOTS 500U /* an offered link has this long to work */

/* Shared with the interrupts: the main loop only touches it with them off. */
static struct {
    bool on, pairing, trial, fresh_id;
    bool busy;
    bool answered;
    uint32_t id, slot, number;
    uint32_t busy_slots, silent_slots, trial_slots;
    air_input_t input;
    air_status_t status;
    uint8_t packet[AIR_CALL_SIZE];
} a;

void air_pad_start(uint32_t id, uint32_t number) {
    const uint32_t irq = soc_irq_off();
    const air_input_t input = a.input;
    a.on = false;
    packet_stop();
    a.busy = false;
    a.answered = false;
    a.fresh_id = false;
    a.trial = false;
    a.pairing = id == 0U;
    a.id = id;
    a.number = number;
    a.busy_slots = 0;
    a.silent_slots = 0;
    a.input = input;
    a.on = true;
    soc_irq_restore(irq);
}

void air_pad_stop(void) {
    const uint32_t irq = soc_irq_off();
    a.on = false;
    a.busy = false;
    a.answered = false;
    packet_stop();
    soc_irq_restore(irq);
}

void air_pad_pause(bool pause) {
    const uint32_t irq = soc_irq_off();
    a.on = !pause;
    a.busy = false;
    packet_stop();
    soc_irq_restore(irq);
}

void air_pad_post(const air_input_t *in) {
    if (!P10_ASSERT(in != NULL)) return;
    const uint32_t irq = soc_irq_off();
    a.input = *in;
    soc_irq_restore(irq);
}

bool air_pad_status(air_status_t *out) {
    if (!P10_ASSERT(out != NULL)) return false;
    const uint32_t irq = soc_irq_off();
    const bool good = a.on && a.answered && !a.pairing;
    *out = a.status;
    soc_irq_restore(irq);
    return good;
}

bool air_pad_pairing(void) {
    const uint32_t irq = soc_irq_off();
    const bool pairing = a.on && (a.pairing || a.trial);
    soc_irq_restore(irq);
    return pairing;
}

bool air_pad_take_id(uint32_t *id) {
    const uint32_t irq = soc_irq_off();
    const bool fresh = a.fresh_id;
    a.fresh_id = false;
    if (fresh) *id = a.id;
    soc_irq_restore(irq);
    return fresh;
}

static void count_slot(void) {
    a.slot = (a.slot + 1U) % AIR_SLOTS;
    if (a.silent_slots < LOST_SLOTS) a.silent_slots++;
    else a.answered = false;
    if (!a.trial) return;
    a.trial_slots++;
    if (a.trial_slots < TRIAL_SLOTS) return;
    a.trial = false; /* the offer led nowhere: ask again */
    a.pairing = true;
}

void air_pad_slot(void) {
    if (!a.on) return;
    count_slot();
    if (a.busy) {
        a.busy_slots++;
        if (a.busy_slots < BUSY_SLOTS) return;
        packet_stop();
    }
    const uint32_t id = a.pairing ? AIR_PUBLIC_ID : a.id;
    if (a.pairing) air_put_pair(a.packet, a.slot, a.number);
    else air_put_input(a.packet, a.slot, &a.input);
    a.busy = true;
    a.busy_slots = 0;
    packet_send(id, air_channel(id, a.slot), a.packet, AIR_CALL_SIZE);
}

static void on_answer(const uint8_t *data, uint32_t len) {
    uint32_t number = 0, id = 0;
    air_status_t status;
    if (a.pairing) {
        if (!air_get_offer(data, len, &number, &id) || number != a.number) return;
        a.id = id;
        a.pairing = false;
        a.trial = true;
        a.trial_slots = 0;
        return;
    }
    if (!air_get_status(data, len, &status)) return;
    a.status = status;
    a.answered = true;
    a.silent_slots = 0;
    a.fresh_id = a.fresh_id || a.trial;
    a.trial = false;
}

void air_pad_event(packet_event_t event, const uint8_t *data, uint32_t len) {
    if (!a.on || !a.busy) return;
    if (event == PACKET_SENT) {
        const uint32_t id = a.pairing ? AIR_PUBLIC_ID : a.id;
        packet_listen(id, air_channel(id, a.slot), ANSWER_US);
        return;
    }
    a.busy = false;
    if (event == PACKET_RECEIVED) on_answer(data, len);
}
