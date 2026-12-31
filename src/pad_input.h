/* Logical controller state, independent of pins, USB and radio. */
#ifndef PAD_INPUT_H
#define PAD_INPUT_H

#include <stdint.h>

/* Bit numbers in pad_input_t.buttons. Saved profiles hold them, so they stay as they are.
 * The first PAD_HID_BUTTONS are HID buttons 1.. in this order, but the first four go by position: hid_report.c. */
typedef enum {
    PAD_A, PAD_B, PAD_X, PAD_Y,
    PAD_L, PAD_R, PAD_ZL, PAD_ZR,
    PAD_MINUS, PAD_PLUS, PAD_L3, PAD_R3,
    PAD_HOME, PAD_CAPTURE,
    PAD_L4, PAD_R4, PAD_PL, PAD_PR,
    PAD_HID_BUTTONS,
    PAD_UP = PAD_HID_BUTTONS, PAD_DOWN, PAD_LEFT, PAD_RIGHT,
    PAD_STAR, PAD_PAIR, /* used by the pad itself, never sent to a host */
    PAD_BUTTONS
} pad_button_t;

#define PAD_BIT(b) (1UL << (uint32_t)(b))

typedef struct {
    uint32_t buttons;       /* PAD_BIT() of each pressed button */
    int16_t lx, ly, rx, ry; /* -32767..32767, right and down positive, as HID expects */
    uint8_t lt, rt;         /* trigger travel; 255 = full. ZL and ZR in buttons are the triggers as buttons */
} pad_input_t;

#define PAD_HAT_NONE 8U

/* D-pad as a hat: 0..7 clockwise from up, or PAD_HAT_NONE. Opposite directions cancel out. */
uint32_t pad_hat(uint32_t buttons) __attribute__((warn_unused_result));

#endif
