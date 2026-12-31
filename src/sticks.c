#include "sticks.h"

#include <stddef.h>

#include "p10.h"
#include "pad_config.h"
#include "stick.h"

#define CENTRE_SAMPLES 16U
#define BEYOND_SAMPLES 4U

static const bool inverted[STICK_AXES] = STICK_INVERTED;

void sticks_init(sticks_t *s, const uint16_t cal[STICK_AXES][3]) {
    if (!P10_ASSERT(s != NULL)) return;
    *s = (sticks_t){.learning = cal == NULL};
    if (cal == NULL) return;
    s->centre_samples = CENTRE_SAMPLES;
    for (uint32_t i = 0; i < STICK_AXES * 3U; i++) s->cal[i / 3U][i % 3U] = cal[i / 3U][i % 3U];
}

void sticks_calibrate(sticks_t *s) {
    if (!P10_ASSERT(s != NULL)) return;
    *s = (sticks_t){.learning = true, .calibrating = true};
}

bool sticks_finish(sticks_t *s) {
    if (!P10_ASSERT(s != NULL && s->calibrating)) return false;
    bool good = s->centre_samples >= CENTRE_SAMPLES;
    for (uint32_t i = 0; i < STICK_AXES; i++) {
        good = good && s->cal[i][1] - s->cal[i][0] >= (int32_t)STICK_TRAVEL_GOOD && s->cal[i][2] - s->cal[i][1] >= (int32_t)STICK_TRAVEL_GOOD;
    }
    if (!good) {
        sticks_init(s, NULL);
        return false;
    }
    s->calibrating = false;
    s->learning = false;
    return true;
}

static void take_centre(sticks_t *s, const uint16_t raw[STICK_AXES]) {
    s->centre_samples++;
    for (uint32_t i = 0; i < STICK_AXES; i++) {
        s->sum[i] += raw[i];
        if (s->centre_samples < CENTRE_SAMPLES) continue;
        uint32_t centre = s->sum[i] / CENTRE_SAMPLES;
        if (centre < STICK_CENTRE_MIN) centre = STICK_CENTRE_MIN;
        if (centre > STICK_CENTRE_MAX) centre = STICK_CENTRE_MAX;
        /* A user calibration starts narrow, so that it shows how far the stick really moves. */
        const uint32_t travel = s->calibrating ? STICK_MIN_TRAVEL : STICK_TRAVEL_DEFAULT;
        s->cal[i][0] = (uint16_t)(centre - travel);
        s->cal[i][1] = (uint16_t)centre;
        s->cal[i][2] = (uint16_t)(centre + travel);
    }
}

/* Widens the range once a reading has been past it a few times in a row, so a single spike does not count. */
static void learn(sticks_t *s, uint32_t axis, uint16_t raw) {
    uint16_t *cal = s->cal[axis];
    if (raw >= cal[0] && raw <= cal[2]) {
        s->beyond[axis] = 0;
        return;
    }
    if (++s->beyond[axis] < BEYOND_SAMPLES) return;
    s->beyond[axis] = 0;
    if (raw < cal[0]) cal[0] = raw < STICK_RAW_MIN ? (uint16_t)STICK_RAW_MIN : raw;
    if (raw > cal[2]) cal[2] = raw > STICK_RAW_MAX ? (uint16_t)STICK_RAW_MAX : raw;
}

static stick_axis_cal_t axis_cal(const sticks_t *s, uint32_t axis) {
    return (stick_axis_cal_t){s->cal[axis][0], s->cal[axis][1], s->cal[axis][2], inverted[axis]};
}

/* From percent to stick.h units. */
static uint16_t dead_zone(uint8_t percent) {
    const uint32_t p = percent > PROFILE_DEAD_ZONE_MAX ? PROFILE_DEAD_ZONE_MAX : percent;
    return (uint16_t)(p * STICK_FULL / 100U);
}

void sticks_update(sticks_t *s, const uint16_t raw[STICK_AXES], const profile_t *profile, pad_input_t *out) {
    if (!P10_ASSERT(s != NULL && raw != NULL && profile != NULL && out != NULL)) return;
    stick_pos_t left = {0, 0};
    stick_pos_t right = {0, 0};
    if (s->centre_samples < CENTRE_SAMPLES) {
        take_centre(s, raw);
    } else {
        for (uint32_t i = 0; s->learning && i < STICK_AXES; i++) learn(s, i, raw[i]);
        const stick_cal_t l = {axis_cal(s, 0), axis_cal(s, 1), dead_zone(profile->left_dead_zone), profile->left_curve};
        const stick_cal_t r = {axis_cal(s, 2), axis_cal(s, 3), dead_zone(profile->right_dead_zone), profile->right_curve};
        if (!s->calibrating) { /* the host sees centred sticks meanwhile */
            left = stick_apply(&l, raw[0], raw[1]);
            right = stick_apply(&r, raw[2], raw[3]);
        }
    }
    out->lx = left.x;
    out->ly = left.y;
    out->rx = right.x;
    out->ry = right.y;
}

static int16_t part_of(int16_t v, uint8_t percent) {
    return (int16_t)((int32_t)v * percent / 100);
}

void sticks_slow(const profile_t *p, uint32_t buttons, pad_input_t *in) {
    if (!P10_ASSERT(p != NULL && in != NULL && p->slow_percent <= 100U) || (buttons & p->slow_buttons) == 0U) return;
    in->rx = part_of(in->rx, p->slow_percent);
    in->ry = part_of(in->ry, p->slow_percent);
    if ((p->slow_flags & SLOW_LEFT) == 0U) return;
    in->lx = part_of(in->lx, p->slow_percent);
    in->ly = part_of(in->ly, p->slow_percent);
}
