/* The pad's end of the link to its adapter. Everything but the two interrupt functions is for the main loop. */
#ifndef AIR_PAD_H
#define AIR_PAD_H

#include "air.h"
#include "packet_radio.h"

/* id: of the known adapter, or 0 to look for a new one. number: random. */
void air_pad_start(uint32_t id, uint32_t number);
void air_pad_stop(void);

/* A short break in which the radio is free. */
void air_pad_pause(bool pause);

/* What to send from now on. */
void air_pad_post(const air_input_t *in);

/* False while no answer has come for a while. */
bool air_pad_status(air_status_t *out) __attribute__((warn_unused_result));

/* Still looking for a new adapter. */
bool air_pad_pairing(void) __attribute__((warn_unused_result));

/* True once after pairing. */
bool air_pad_take_id(uint32_t *id) __attribute__((warn_unused_result));

/* Interrupts: once every AIR_SLOT_US, and what the radio did. */
void air_pad_slot(void);
void air_pad_event(packet_event_t event, const uint8_t *data, uint32_t len);

#endif
