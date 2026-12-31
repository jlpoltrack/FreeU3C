#include "air_dongle.h"

#include <stddef.h>

#include "p10.h"
#include "soc.h"

#define LATE_US 150U /* a packet may end this much after it is due */
#define MISSES_MAX 40U /* then the pad is searched: its clock has hardly moved until then */
#define SEARCH_US ((AIR_CHANNELS + 2U) * AIR_SLOT_US) /* on one channel: the pad passes every channel in this time */
#define PAIR_TURN 4U /* every so many searches one is for new pads */
#define TRIAL_TURNS 25U /* a pad that was offered a link has 0.5 s to use it */
#define STUCK_US 100000U

typedef enum { SEARCHING, FOLLOWING, ANSWERING, OFFERING } step_t;

/* Shared with the interrupt: the main loop only touches it with interrupts off. */
static struct {
    bool on, open, heard, fresh_id;
    step_t step;
    uint32_t id, new_id, trial_id;
    uint32_t listening; /* the ID listened for */
    uint32_t turn, trial_turns;
    uint32_t slot, misses; /* of the last packet, and lost since */
    uint32_t heard_us, event_us; /* when the last packet ended; when the radio last did anything */
    uint32_t input_ms;
    air_input_t input;
    air_status_t status;
    uint8_t packet[AIR_ANSWER_SIZE];
} d;

/* The next channel for the pad we know, the one that was just offered a link, or one that wants to pair. */
static void search(void) {
    d.step = SEARCHING;
    d.turn++;
    if (d.trial_id != 0U) {
        d.trial_turns++;
        if (d.trial_turns > TRIAL_TURNS) d.trial_id = 0;
    }
    if (d.trial_id != 0U) d.listening = d.trial_id;
    else if (d.open && (d.id == 0U || d.turn % PAIR_TURN == 0U)) d.listening = AIR_PUBLIC_ID;
    else d.listening = d.id;
    if (d.listening == 0U) d.listening = AIR_PUBLIC_ID; /* closed: what is heard there is ignored */
    packet_listen(d.listening, air_channel(d.listening, d.turn), SEARCH_US);
}

/* Listens where the pad sends next. */
static void follow(void) {
    const uint32_t passed = soc_micros() - d.heard_us;
    while (d.misses < MISSES_MAX && passed >= (d.misses + 1U) * AIR_SLOT_US) d.misses++;
    if (d.misses >= MISSES_MAX) {
        search();
        return;
    }
    const uint32_t ahead = d.misses + 1U;
    d.step = FOLLOWING;
    packet_listen(d.listening, air_channel(d.listening, d.slot + ahead), ahead * AIR_SLOT_US + LATE_US - passed);
}

void air_dongle_start(uint32_t id) {
    const uint32_t irq = soc_irq_off();
    packet_stop();
    d.id = id;
    d.on = true;
    d.trial_id = 0;
    d.event_us = soc_micros();
    search();
    soc_irq_restore(irq);
}

void air_dongle_stop(void) {
    const uint32_t irq = soc_irq_off();
    d.on = false;
    packet_stop();
    soc_irq_restore(irq);
}

void air_dongle_pause(bool pause) {
    const uint32_t irq = soc_irq_off();
    packet_stop();
    d.on = !pause;
    d.event_us = soc_micros();
    if (d.on) search();
    soc_irq_restore(irq);
}

void air_dongle_open(bool open, uint32_t new_id) {
    if (!P10_ASSERT(!open || air_id_good(new_id))) return;
    const uint32_t irq = soc_irq_off();
    d.open = open;
    d.new_id = new_id;
    soc_irq_restore(irq);
}

void air_dongle_post(const air_status_t *status) {
    if (!P10_ASSERT(status != NULL)) return;
    const uint32_t irq = soc_irq_off();
    d.status = *status;
    soc_irq_restore(irq);
}

bool air_dongle_input(air_input_t *out, uint32_t limit_ms) {
    if (!P10_ASSERT(out != NULL)) return false;
    const uint32_t irq = soc_irq_off();
    const uint32_t age = soc_millis() - d.input_ms;
    if (age > limit_ms) d.heard = false; /* also so that it cannot look new again when the clock wraps */
    const bool heard = d.heard;
    if (heard) *out = d.input;
    soc_irq_restore(irq);
    return heard;
}

bool air_dongle_take_id(uint32_t *id) {
    const uint32_t irq = soc_irq_off();
    const bool fresh = d.fresh_id;
    d.fresh_id = false;
    if (fresh) *id = d.id;
    soc_irq_restore(irq);
    return fresh;
}

void air_dongle_watch(void) {
    const uint32_t irq = soc_irq_off();
    if (d.on && soc_micros() - d.event_us > STUCK_US) {
        packet_stop();
        d.event_us = soc_micros();
        search();
    }
    soc_irq_restore(irq);
}

/* A call from the pad: true if it gets an answer. */
static bool take_call(const uint8_t *data, uint32_t len) {
    uint32_t slot = 0, number = 0;
    air_input_t input = {0};
    if (d.listening == AIR_PUBLIC_ID) {
        if (!d.open || !air_get_pair(data, len, &slot, &number)) return false;
        d.trial_id = d.new_id;
        d.trial_turns = 0;
        d.step = OFFERING;
        air_put_offer(d.packet, number, d.new_id);
    } else {
        if (!air_get_input(data, len, &slot, &input)) return false;
        d.input = input;
        d.input_ms = soc_millis();
        d.heard = true;
        if (d.listening == d.trial_id) { /* the pad has taken the offer */
            d.id = d.trial_id;
            d.trial_id = 0;
            d.fresh_id = true;
        }
        d.step = ANSWERING;
        air_put_status(d.packet, &d.status);
    }
    d.slot = slot;
    d.misses = 0;
    d.heard_us = d.event_us;
    return true;
}

void air_dongle_event(packet_event_t event, const uint8_t *data, uint32_t len) {
    if (!d.on) return;
    d.event_us = soc_micros();
    if (event == PACKET_RECEIVED && (d.step == SEARCHING || d.step == FOLLOWING) && take_call(data, len)) {
        packet_send(d.listening, air_channel(d.listening, d.slot), d.packet, AIR_ANSWER_SIZE);
    } else if (d.step == SEARCHING || d.step == OFFERING) {
        search();
    } else {
        follow();
    }
}
