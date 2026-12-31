/* A profile: what each button does, turbo, stick response, gyro and slow aiming, a shift layer and macros. Applies in every mode. Its bytes in
 * memory are also its form in flash and in the web page: web/profile.js holds the same layout. */
#ifndef PROFILE_H
#define PROFILE_H

#include <stdbool.h>
#include <stdint.h>

#include "pad_input.h"

#define PROFILE_COUNT PAD_PROFILES /* from pad_config.h, to be included by whoever uses it */
#define PROFILE_VERSION 3U
#define PROFILE_DEAD_ZONE_MAX 30U /* percent of full travel */
#define PROFILE_NOTHING 0x80000000U /* in map: the button does nothing */
#define PROFILE_KEYS ((uint32_t)PAD_STAR) /* every button a host can see */

#define BACK_BUTTONS 4U /* L4, R4, PL, PR: PAD_L4 and the three after it */
_Static_assert(PAD_R4 == PAD_L4 + 1 && PAD_PL == PAD_L4 + 2 && PAD_PR == PAD_L4 + 3, "back buttons must be in a row");

#define PROFILE_BACK (PAD_BIT(PAD_L4) | PAD_BIT(PAD_R4) | PAD_BIT(PAD_PL) | PAD_BIT(PAD_PR))
#define PROFILE_DPAD (PAD_BIT(PAD_UP) | PAD_BIT(PAD_DOWN) | PAD_BIT(PAD_LEFT) | PAD_BIT(PAD_RIGHT))
/* Everything but the D-pad, as the manual says, and Home: that also switches the pad off. */
#define PROFILE_CAN_TURBO ((PAD_BIT(PAD_HID_BUTTONS) - 1U) & ~(PROFILE_BACK | PAD_BIT(PAD_HOME)))
#define PROFILE_CAN_MAP (PROFILE_CAN_TURBO | PROFILE_DPAD) /* what a button or a macro may press */

#define PROFILE_CAN_HOLD (PROFILE_CAN_MAP | PROFILE_BACK) /* what may switch gyro aiming, slow aiming or the shift layer */
#define PROFILE_CURVE_MAX 100
#define SLOW_MIN 10U /* percent of the stick; at most 100 */
#define SLOW_LEFT 1U /* flag: the left stick too, not only the right one and the gyro */
#define GYRO_SPEED_MIN 3U
#define GYRO_SPEED_MAX 60U
#define GYRO_START_MAX 40U
#define GYRO_INVERT_X 1U /* flags */
#define GYRO_INVERT_Y 2U
#define GYRO_TILT 4U /* left and right by tilting the pad to the side, not by turning it */
enum { GYRO_OFF, GYRO_HELD, GYRO_ALWAYS, GYRO_UNLESS_HELD, GYRO_MODES };

#define MACRO_STEPS 32U
#define MACRO_REPEAT 1U    /* flag: again and again while held, else once per press */
#define MACRO_UNIT_MS 10U
#define MACRO_MIN_UNITS 2U /* shorter steps could fall between two Bluetooth reports */
#define MACRO_BUTTONS(step) ((step) & 0x3FFFFFU)
#define MACRO_UNITS(step) ((step) >> 22) /* how long */

typedef struct {
    uint8_t steps, flags;
    uint16_t reserved; /* 0 */
} macro_info_t;

typedef struct {
    uint8_t version;
    uint8_t left_dead_zone, right_dead_zone;
    uint8_t reserved;           /* 0 */
    uint32_t turbo;             /* turbo while held, counted after mapping */
    uint32_t map[PROFILE_KEYS]; /* buttons to press instead; 0 = itself */
    macro_info_t macro[BACK_BUTTONS]; /* one with steps replaces the mapping */
    uint32_t step[BACK_BUTTONS][MACRO_STEPS]; /* 0 after the last one */
    int8_t left_curve, right_curve; /* percent: above 0 finer near the centre, below 0 quicker */
    uint8_t gyro_mode, gyro_flags;  /* gyro aiming, in generic and Xbox mode */
    uint32_t gyro_buttons;          /* any of these, for the modes that need one */
    uint8_t gyro_speed;             /* that gives a full stick, in 10 degrees/s */
    uint8_t gyro_start;             /* percent of the stick that the slowest movement gives */
    uint8_t slow_percent, slow_flags; /* slow aiming */
    uint32_t shift_buttons;           /* any of these held = shift layer. They do nothing else */
    uint32_t slow_buttons;            /* any of these held = slow aiming; 0 = never */
    uint32_t shift_map[PROFILE_KEYS]; /* as map, in the shift layer; 0 = as without shift */
    uint8_t spare[84];               /* 0. A new feature that is off at 0 can use some without a new version */
} profile_t;

#define PROFILE_SIZE 816U
_Static_assert(sizeof(profile_t) == PROFILE_SIZE, "layout is shared with the web page");

void profile_default(profile_t *p);
bool profile_valid(const profile_t *p) __attribute__((warn_unused_result));

#endif
