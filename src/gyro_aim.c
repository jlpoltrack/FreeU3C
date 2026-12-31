#include "gyro_aim.h"

#include <stddef.h>

#include "p10.h"
#include "stick.h"

#define COUNTS_PER_10_DPS 164 /* 16.384 per degree/s */
#define STILL_COUNTS 8U       /* 0.5 degrees/s: sensor noise */

bool gyro_aim_active(const profile_t *p, uint32_t buttons) {
    if (!P10_ASSERT(p != NULL)) return false;
    const bool held = (buttons & p->gyro_buttons) != 0U;
    switch (p->gyro_mode) {
        case GYRO_HELD: return held;
        case GYRO_UNLESS_HELD: return !held;
        case GYRO_ALWAYS: return true;
        default: return false;
    }
}

static uint32_t length(int32_t x, int32_t y) {
    return stick_isqrt((uint32_t)(x * x) + (uint32_t)(y * y));
}

static int32_t clamp(int32_t v, int32_t limit) {
    if (v > limit) return limit;
    return v < -limit ? -limit : v;
}

/* Signs from the Switch's axes: X forward, Y left, Z up. A stick is positive to the right and down. */
void gyro_aim_apply(const profile_t *p, const motion_t *m, pad_input_t *in) {
    if (!P10_ASSERT(p != NULL && m != NULL && in != NULL && p->gyro_speed != 0U)) return;
    const int32_t full = (int32_t)p->gyro_speed * COUNTS_PER_10_DPS;
    int32_t x = clamp((p->gyro_flags & GYRO_TILT) != 0U ? m->gyro[0] : -(int32_t)m->gyro[2], full);
    int32_t y = clamp(m->gyro[1], full);
    if ((p->gyro_flags & GYRO_INVERT_X) != 0U) x = -x;
    if ((p->gyro_flags & GYRO_INVERT_Y) != 0U) y = -y;
    const uint32_t speed = length(x, y);
    if (speed < STILL_COUNTS) return;
    /* Games ignore small stick values. Start above that, unless the stick itself is already past it. */
    const int32_t start = in->rx == 0 && in->ry == 0 ? (int32_t)p->gyro_start * STICK_FULL / 100 : 0;
    const int32_t reach = (int32_t)speed > full ? full : (int32_t)speed;
    const int32_t wanted = start + (STICK_FULL - start) * reach / full;
    x = in->rx + x * wanted / (int32_t)speed;
    y = in->ry + y * wanted / (int32_t)speed;
    x = clamp(x, STICK_FULL);
    y = clamp(y, STICK_FULL);
    const int32_t sum = (int32_t)length(x, y);
    if (sum > STICK_FULL) {
        x = x * STICK_FULL / sum;
        y = y * STICK_FULL / sum;
    }
    in->rx = (int16_t)x;
    in->ry = (int16_t)y;
}
