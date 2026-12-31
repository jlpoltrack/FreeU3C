/* The YC3121's radio core. It runs microcode from the user's own firmware file, and its clock also drives USB and
 * the ADC. Commands and events are in bt_link.c. radio_start takes about 0.25 s, plus up to 1 s without an answer. */
#ifndef RADIO_CORE_H
#define RADIO_CORE_H

#include <stdint.h>

#include "radio.h"

/* How long the core took to answer at the last start. */
bool radio_was_ready(void) __attribute__((warn_unused_result)); /* at the last start */
uint32_t radio_ready_ms(void) __attribute__((warn_unused_result));

/* The memory shared with the core: 64 KB, holding both rings. */
volatile uint8_t *radio_window(void) __attribute__((warn_unused_result));

/* Tells the core that its events were taken. Call it after reading the ring. */
void radio_events_taken(void);

#endif
