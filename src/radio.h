/* Starts the radio. Each pad has its own. Bluetooth itself is behind bt.h. */
#ifndef RADIO_H
#define RADIO_H

#include <stdbool.h>

#include "mode.h"

/* Call it before adc_init and usb_link_start, and with USB stopped: on some chips both use the radio's clock.
 * May take a second. False if the radio does not answer. */
bool radio_start(void) __attribute__((warn_unused_result));

/* The wireless link that the pad's switch asks for, if it has one. Another one needs a restart. */
pad_link_t radio_link(void) __attribute__((warn_unused_result));

#endif
