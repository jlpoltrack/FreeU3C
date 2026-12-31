/* The adapter's end of the link. air_dongle_event is for the radio's interrupt, the rest for the main loop. */
#ifndef AIR_DONGLE_H
#define AIR_DONGLE_H

#include "air.h"
#include "packet_radio.h"

/* id: of the known pad, or 0. */
void air_dongle_start(uint32_t id);
void air_dongle_stop(void);

/* A short break in which the radio is free. */
void air_dongle_pause(bool pause);

/* Whether a new pad may pair now, and the ID it would get: good, and never used before. */
void air_dongle_open(bool open, uint32_t new_id);

/* The answer from now on. */
void air_dongle_post(const air_status_t *status);

/* The newest state of the pad. False if none has come within the last limit_ms. */
bool air_dongle_input(air_input_t *out, uint32_t limit_ms) __attribute__((warn_unused_result));

/* True once after pairing. */
bool air_dongle_take_id(uint32_t *id) __attribute__((warn_unused_result));

/* Call it every tick: starts the radio again if it went silent. */
void air_dongle_watch(void);

void air_dongle_event(packet_event_t event, const uint8_t *data, uint32_t len);

#endif
