#include "profile.h"

#include <stddef.h>

#include "p10.h"

#define DEAD_ZONE_DEFAULT 8U
#define GYRO_SPEED_DEFAULT 20U
#define GYRO_START_DEFAULT 15U
#define SLOW_DEFAULT 40U

void profile_default(profile_t *p) {
    if (!P10_ASSERT(p != NULL)) return;
    *p = (profile_t){.version = PROFILE_VERSION, .left_dead_zone = DEAD_ZONE_DEFAULT, .right_dead_zone = DEAD_ZONE_DEFAULT,
                      .gyro_speed = GYRO_SPEED_DEFAULT, .gyro_start = GYRO_START_DEFAULT,
                      .slow_percent = SLOW_DEFAULT};
}

static bool map_valid(const uint32_t map[PROFILE_KEYS]) {
    bool good = map[PAD_HOME] == 0U;
    for (uint32_t i = 0; i < PROFILE_KEYS; i++) {
        good = good && (map[i] == PROFILE_NOTHING || (map[i] & ~PROFILE_CAN_MAP) == 0U);
    }
    return good;
}

static bool macro_valid(const macro_info_t *m, const uint32_t steps[MACRO_STEPS]) {
    if (m->steps > MACRO_STEPS || (m->flags & ~MACRO_REPEAT) != 0U || m->reserved != 0U) return false;
    if (m->steps == 0U && m->flags != 0U) return false;
    bool good = true;
    for (uint32_t i = 0; i < MACRO_STEPS; i++) {
        const uint32_t s = steps[i];
        if (i >= m->steps) good = good && s == 0U;
        else good = good && MACRO_UNITS(s) >= MACRO_MIN_UNITS && (MACRO_BUTTONS(s) & ~PROFILE_CAN_MAP) == 0U;
    }
    return good;
}

static bool curve_valid(int8_t curve) {
    return curve >= -PROFILE_CURVE_MAX && curve <= PROFILE_CURVE_MAX;
}

static bool aim_valid(const profile_t *p) {
    bool good = curve_valid(p->left_curve) && curve_valid(p->right_curve) && p->gyro_mode < (uint8_t)GYRO_MODES &&
                (p->gyro_flags & ~(GYRO_INVERT_X | GYRO_INVERT_Y | GYRO_TILT)) == 0U &&
                (p->gyro_buttons & ~PROFILE_CAN_HOLD) == 0U && p->gyro_speed >= GYRO_SPEED_MIN &&
                p->gyro_speed <= GYRO_SPEED_MAX && p->gyro_start <= GYRO_START_MAX;
    for (uint32_t i = 0; i < sizeof(p->spare); i++) good = good && p->spare[i] == 0U;
    return good;
}

static bool hold_valid(const profile_t *p) {
    return (p->shift_buttons & ~PROFILE_CAN_HOLD) == 0U && (p->slow_buttons & ~PROFILE_CAN_HOLD) == 0U &&
           p->slow_percent >= SLOW_MIN && p->slow_percent <= 100U && (p->slow_flags & ~SLOW_LEFT) == 0U;
}

bool profile_valid(const profile_t *p) {
    if (!P10_ASSERT(p != NULL)) return false;
    bool good = p->version == PROFILE_VERSION && p->left_dead_zone <= PROFILE_DEAD_ZONE_MAX &&
                p->right_dead_zone <= PROFILE_DEAD_ZONE_MAX && p->reserved == 0U &&
                (p->turbo & ~PROFILE_CAN_TURBO) == 0U && map_valid(p->map) && map_valid(p->shift_map) &&
                hold_valid(p) && aim_valid(p);
    for (uint32_t i = 0; i < BACK_BUTTONS; i++) good = good && macro_valid(&p->macro[i], p->step[i]);
    return good;
}
