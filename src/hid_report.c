#include "hid_report.h"

#include <stddef.h>

#include "live.h"
#include "p10.h"
#include "profile_report.h"
#include "settings.h"

/* Both descriptors: the gamepad, up to its sticks. */
#define GAMEPAD \
    0x05, 0x01,             /* Usage Page (Generic Desktop) */                   \
    0x09, 0x05,             /* Usage (Gamepad) */                                \
    0xA1, 0x01,             /* Collection (Application) */                       \
    0x85, HID_REPORT_ID,    /*   Report ID */                                    \
    0x05, 0x09,             /*   Usage Page (Button) */                          \
    0x19, 0x01,             /*   Usage Minimum (1) */                            \
    0x29, PAD_HID_BUTTONS,  /*   Usage Maximum (18) */                           \
    0x15, 0x00,             /*   Logical Minimum (0) */                          \
    0x25, 0x01,             /*   Logical Maximum (1) */                          \
    0x75, 0x01,             /*   Report Size (1) */                              \
    0x95, PAD_HID_BUTTONS,  /*   Report Count (18) */                            \
    0x81, 0x02,             /*   Input (Data, Variable, Absolute) */             \
    0x95, 0x02,             /*   Report Count (2): padding */                    \
    0x81, 0x03,             /*   Input (Constant) */                             \
    0x05, 0x01,             /*   Usage Page (Generic Desktop) */                 \
    0x09, 0x39,             /*   Usage (Hat switch) */                           \
    0x25, 0x07,             /*   Logical Maximum (7) */                          \
    0x35, 0x00,             /*   Physical Minimum (0) */                         \
    0x46, 0x3B, 0x01,       /*   Physical Maximum (315) */                       \
    0x65, 0x14,             /*   Unit (degrees) */                               \
    0x75, 0x04,             /*   Report Size (4) */                              \
    0x95, 0x01,             /*   Report Count (1) */                             \
    0x81, 0x42,             /*   Input (Data, Variable, Absolute, Null state) */ \
    0x65, 0x00,             /*   Unit (none) */                                  \
    0x45, 0x00,             /*   Physical Maximum (0): same as logical */        \
    0x09, 0x30, 0x09, 0x31, /*   Usage (X), Usage (Y): left stick */             \
    0x09, 0x32, 0x09, 0x35, /*   Usage (Z), Usage (Rz): right stick */           \
    0x16, 0x01, 0x80,       /*   Logical Minimum (-32767) */                     \
    0x26, 0xFF, 0x7F,       /*   Logical Maximum (32767) */                      \
    0x75, 0x10,             /*   Report Size (16) */                             \
    0x95, 0x04,             /*   Report Count (4) */                             \
    0x81, 0x02              /*   Input (Data, Variable, Absolute) */

/* The settings collection. */
#define SETTINGS \
    0x06, 0x3C, 0xFF,       /* Usage Page (vendor 0xFF3C): settings, for web/index.html */ \
    0x09, 0x01,             /* Usage (1) */                                                \
    0xA1, 0x01,             /* Collection (Application) */                                 \
    0x85, SETTINGS_REPORT_ID, /* Report ID */                                              \
    0x09, 0x02,             /*   Usage (2) */                                              \
    0x15, 0x00,             /*   Logical Minimum (0) */                                    \
    0x26, 0xFF, 0x00,       /*   Logical Maximum (255) */                                  \
    0x75, 0x08,             /*   Report Size (8) */                                        \
    0x95, SETTINGS_REPORT_SIZE - 1U, /* Report Count (16) */                               \
    0xB1, 0x02,             /*   Feature (Data, Variable, Absolute) */                     \
    0x85, BOOT_REPORT_ID,   /*   Report ID */                                              \
    0x09, 0x03,             /*   Usage (3) */                                              \
    0x95, BOOT_REPORT_SIZE - 1U, /* Report Count (7) */                                    \
    0xB1, 0x02,             /*   Feature (Data, Variable, Absolute) */                     \
    0x85, PROFILE_REPORT_ID, /*  Report ID */                                              \
    0x09, 0x04,             /*   Usage (4) */                                              \
    0x95, PROFILE_REPORT_SIZE - 1U, /* Report Count (55) */                                \
    0xB1, 0x02,             /*   Feature (Data, Variable, Absolute) */                     \
    0x85, LIVE_REPORT_ID,   /*   Report ID */                                              \
    0x09, 0x05,             /*   Usage (5) */                                              \
    0x95, LIVE_SIZE,        /*   Report Count (60) */                                      \
    0xB1, 0x02,             /*   Feature (Data, Variable, Absolute) */                     \
    0xC0                    /* End Collection */

const uint8_t hid_report_descriptor[] = {GAMEPAD, 0xC0 /* End Collection */, SETTINGS};
const uint8_t hid_idle_descriptor[] = {SETTINGS};
const uint16_t hid_idle_descriptor_len = sizeof(hid_idle_descriptor);

const uint8_t hid_report_descriptor_analog[] = {
    GAMEPAD,
    0x05, 0x02,             /*   Usage Page (Simulation Controls) */
    0x09, 0xC5, 0x09, 0xC4, /*   Usage (Brake), Usage (Accelerator): left and right trigger */
    0x15, 0x00,             /*   Logical Minimum (0) */
    0x26, 0xFF, 0x00,       /*   Logical Maximum (255) */
    0x75, 0x08,             /*   Report Size (8) */
    0x95, 0x02,             /*   Report Count (2) */
    0x81, 0x02,             /*   Input (Data, Variable, Absolute) */
    0xC0,                   /* End Collection */
    SETTINGS
};

_Static_assert(sizeof(hid_report_descriptor) == HID_DESCRIPTOR_SIZE, "update HID_DESCRIPTOR_SIZE");
_Static_assert(sizeof(hid_report_descriptor_analog) == HID_DESCRIPTOR_SIZE_ANALOG, "update HID_DESCRIPTOR_SIZE_ANALOG");

static void put_axis(uint8_t *p, int16_t v) {
    p[0] = (uint8_t)((uint16_t)v & 0xFFU);
    p[1] = (uint8_t)((uint16_t)v >> 8);
}

/* Bits 0 to 3, the face buttons: a host expects 1 bottom, 2 right, 3 left, 4 top, while pad_button_t has A (right), B (bottom), X (top), Y (left). */
static uint32_t by_position(uint32_t buttons) {
    return (buttons & ~0xFU) | ((buttons & 0x5U) << 1) | ((buttons & 0xAU) >> 1);
}

uint32_t hid_report_build(const pad_input_t *in, bool analog, uint8_t *out, uint32_t size) {
    const uint32_t len = analog ? HID_REPORT_SIZE_ANALOG : HID_REPORT_SIZE;
    if (!P10_ASSERT(in != NULL && out != NULL && size >= len)) return 0;
    const uint32_t bits = (by_position(in->buttons) & (PAD_BIT(PAD_HID_BUTTONS) - 1U)) | (pad_hat(in->buttons) << 20);
    out[0] = HID_REPORT_ID;
    out[1] = (uint8_t)(bits & 0xFFU);
    out[2] = (uint8_t)((bits >> 8) & 0xFFU);
    out[3] = (uint8_t)((bits >> 16) & 0xFFU);
    put_axis(&out[4], in->lx);
    put_axis(&out[6], in->ly);
    put_axis(&out[8], in->rx);
    put_axis(&out[10], in->ry);
    if (analog) {
        out[12] = in->lt;
        out[13] = in->rt;
    }
    return len;
}
