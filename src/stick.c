#include "stick.h"

#include <stddef.h>

#include "p10.h"

static bool axis_valid(const stick_axis_cal_t *a) {
    return a->min < a->centre && a->centre < a->max && (uint32_t)a->centre - a->min >= STICK_MIN_TRAVEL &&
           (uint32_t)a->max - a->centre >= STICK_MIN_TRAVEL;
}

bool stick_cal_valid(const stick_cal_t *cal) {
    if (!P10_ASSERT(cal != NULL)) return false;
    return axis_valid(&cal->x) && axis_valid(&cal->y) && cal->dead_zone < STICK_FULL;
}

static int32_t axis_scale(const stick_axis_cal_t *a, uint16_t raw) {
    const uint16_t low = raw < a->min ? a->min : raw;
    const int32_t clamped = low > a->max ? a->max : low;
    const int32_t delta = clamped - a->centre;
    const int32_t travel = delta < 0 ? a->centre - a->min : a->max - a->centre;
    const int32_t out = delta * STICK_FULL / travel;
    return a->invert ? -out : out;
}

/* One result bit per pass. */
uint32_t stick_isqrt(uint32_t v) {
    uint32_t root = 0;
    for (uint32_t bit = 1UL << 15; bit != 0U; bit >>= 1) {
        const uint32_t trial = root | bit;
        if (trial * trial <= v) root = trial;
    }
    return root;
}

static int32_t towards_cube(int32_t v, int32_t percent) {
    const int32_t cube = v * v / STICK_FULL * v / STICK_FULL;
    return v + (cube - v) * percent / 100;
}

int32_t stick_curve(int32_t v, int8_t curve) {
    if (!P10_ASSERT(v >= 0 && v <= STICK_FULL && curve >= -100 && curve <= 100)) return 0;
    if (curve == 0) return v;
    return curve > 0 ? towards_cube(v, curve) : STICK_FULL - towards_cube(STICK_FULL - v, -curve);
}

stick_pos_t stick_apply(const stick_cal_t *cal, uint16_t raw_x, uint16_t raw_y) {
    const stick_pos_t centred = {0, 0};
    if (!stick_cal_valid(cal)) return centred;
    const int32_t x = axis_scale(&cal->x, raw_x);
    const int32_t y = axis_scale(&cal->y, raw_y);
    const int32_t radius = (int32_t)stick_isqrt((uint32_t)(x * x) + (uint32_t)(y * y));
    if (radius <= cal->dead_zone) return centred;
    /* Past full travel (the corners) only the direction is kept: the output stays in the circle. */
    const int32_t reach = radius > STICK_FULL ? STICK_FULL : radius;
    const int32_t moved = (reach - cal->dead_zone) * STICK_FULL / (STICK_FULL - cal->dead_zone);
    const int32_t wanted = stick_curve(moved, cal->curve);
    return (stick_pos_t){.x = (int16_t)(x * wanted / radius), .y = (int16_t)(y * wanted / radius)};
}
