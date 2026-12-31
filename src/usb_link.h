/* The pad as a USB device, in any of the modes. Call radio_start first (radio.h). */
#ifndef USB_LINK_H
#define USB_LINK_H

#include <stdbool.h>
#include <stdint.h>

#include "mode.h"

/* c must stay valid and must not change mode. */
bool usb_link_start(mode_config_t *c) __attribute__((warn_unused_result));
void usb_link_stop(void);

/* Runs the USB stack and sends a report if one is due. Call it every tick. */
void usb_link_task(const pad_state_t *s);

/* The host has set the pad up and is awake. */
bool usb_link_active(void) __attribute__((warn_unused_result));

/* The host has set the pad up, awake or not. */
bool usb_link_mounted(void) __attribute__((warn_unused_result));

/* Asks a sleeping host to wake up, if it allows that. */
void usb_link_wake_host(void);

/* The computer has at least tried to set the device up. Not every pad has it. */
bool usb_dcd_was_reset(void) __attribute__((warn_unused_result));

/* Upkeep of the pad's USB driver, called by usb_link_task. */
void usb_dcd_poll(void);

#endif
