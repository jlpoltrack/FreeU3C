/* Generic HID gamepad: 18 buttons, hat, two 16-bit sticks, and the triggers on a pad where they are analog. The same report serves USB and Bluetooth. */
#ifndef HID_REPORT_H
#define HID_REPORT_H

#include <stdbool.h>
#include <stdint.h>

#include "pad_input.h"

#define HID_REPORT_ID 1U
#define HID_REPORT_SIZE 12U /* with the report ID */
#define HID_DESCRIPTOR_SIZE 119U
#define HID_REPORT_SIZE_ANALOG 14U
#define HID_DESCRIPTOR_SIZE_ANALOG 136U

/* Feature report that sends the pad to its bootloader: the ID, "BOOT", zeros. */
#define BOOT_REPORT_ID 3U
#define BOOT_REPORT_SIZE 8U

/* No sizes here: they would defeat the checks in hid_report.c. */
extern const uint8_t hid_idle_descriptor[]; /* an adapter without its pad: only the settings part */
extern const uint16_t hid_idle_descriptor_len;
extern const uint8_t hid_report_descriptor[];
extern const uint8_t hid_report_descriptor_analog[]; /* with the triggers as axes too */

/* Returns the length, or 0 if it does not fit. */
uint32_t hid_report_build(const pad_input_t *in, bool analog, uint8_t *out, uint32_t size) __attribute__((warn_unused_result));

#endif
