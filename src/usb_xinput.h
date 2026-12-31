/* The Xbox 360 controller's vendor USB interface: two interrupt endpoints without a HID descriptor. */
#ifndef USB_XINPUT_H
#define USB_XINPUT_H

#include <stdbool.h>
#include <stdint.h>

#include "mode.h"

void xinput_start(mode_config_t *c);
bool xinput_ready(void) __attribute__((warn_unused_result));
bool xinput_send(const uint8_t *data, uint32_t len) __attribute__((warn_unused_result));

#endif
