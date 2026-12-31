/* Profiles: validity, transfer in blocks, macros. */
#include <stddef.h>
#include <string.h>

#include "check.h"
#include "macro.h"
#include "pad_config.h"
#include "profile_report.h"

#define A PAD_BIT(PAD_A)
#define B PAD_BIT(PAD_B)
#define STEP(buttons, ms) ((buttons) | (uint32_t)(ms) / MACRO_UNIT_MS << 22)

static profile_t profiles[PROFILE_COUNT];
static profile_report_t r;
static bool changed;

/* tests/test_web_settings.mjs builds the same profile and checks the page against the same bytes. */
static profile_t example(void) {
    profile_t p;
    profile_default(&p);
    p.left_dead_zone = 5;
    p.turbo = PAD_BIT(PAD_Y);
    p.map[PAD_A] = B;
    p.map[PAD_MINUS] = PROFILE_NOTHING;
    p.map[PAD_L4] = A | PAD_BIT(PAD_RIGHT);
    p.macro[1] = (macro_info_t){.steps = 2, .flags = MACRO_REPEAT};
    p.step[1][0] = STEP(A | PAD_BIT(PAD_DOWN), 50);
    p.step[1][1] = STEP(0, 10230);
    p.left_curve = -30;
    p.right_curve = 40;
    p.gyro_mode = GYRO_HELD;
    p.gyro_flags = GYRO_TILT | GYRO_INVERT_Y;
    p.gyro_buttons = PAD_BIT(PAD_PL);
    p.gyro_speed = 25;
    p.gyro_start = 10;
    p.slow_percent = 25;
    p.slow_flags = SLOW_LEFT;
    p.shift_buttons = PAD_BIT(PAD_PR);
    p.slow_buttons = PAD_BIT(PAD_L4);
    p.shift_map[PAD_B] = A;
    p.shift_map[PAD_A] = PAD_BIT(PAD_DOWN);
    p.shift_map[PAD_X] = PROFILE_NOTHING;
    return p;
}

static void test_layout(void) {
    static const struct { uint16_t at; uint8_t value; } want[] = {
        {0, 3}, {1, 5}, {2, 8}, {4, 0x08}, {8, 0x02}, {43, 0x80}, {64, 1}, {66, 0x20}, {100, 2}, {101, 1},
        {240, 0x01}, {242, 0x48}, {243, 0x01}, {246, 0xC0}, {247, 0xFF},
        {624, 0xE2}, {625, 40}, {626, 1}, {627, 6}, {630, 1}, {632, 25}, {633, 10},
        {634, 25}, {635, 1}, {638, 2}, {641, 0x40}, {648, 1}, {646, 0x08}, {655, 0x80}};
    const profile_t p = example();
    uint8_t bytes[PROFILE_SIZE], expected[PROFILE_SIZE] = {0};
    for (uint32_t i = 0; i < sizeof want / sizeof want[0]; i++) expected[want[i].at] = want[i].value;
    memcpy(bytes, &p, sizeof bytes);
    CHECK(profile_valid(&p) && memcmp(bytes, expected, sizeof bytes) == 0);
}

static void test_valid(void) {
    profile_t p;
    profile_default(&p);
    CHECK(profile_valid(&p));
#define BAD(change) do { p = example(); change; CHECK(!profile_valid(&p)); } while (false)
    BAD(p.version = 2);
    BAD(p.slow_percent = 9);
    BAD(p.slow_percent = 101);
    BAD(p.slow_flags = 2);
    BAD(p.slow_buttons = PAD_BIT(PAD_HOME));
    BAD(p.shift_buttons = PAD_BIT(PAD_HOME));
    BAD(p.shift_map[PAD_HOME] = PROFILE_NOTHING);
    BAD(p.shift_map[PAD_B] = PAD_BIT(PAD_L4));
    BAD(p.left_curve = 101);
    BAD(p.right_curve = -101);
    BAD(p.gyro_mode = GYRO_MODES);
    BAD(p.gyro_flags = 8);
    BAD(p.gyro_buttons = PAD_BIT(PAD_HOME));
    BAD(p.gyro_speed = 2);
    BAD(p.gyro_speed = 61);
    BAD(p.gyro_start = 41);
    BAD(p.spare[83] = 1);
    BAD(p.left_dead_zone = 31);
    BAD(p.right_dead_zone = 31);
    BAD(p.reserved = 1);
    BAD(p.turbo = PAD_BIT(PAD_UP));
    BAD(p.turbo = PAD_BIT(PAD_HOME));
    BAD(p.map[PAD_B] = PAD_BIT(PAD_HOME));
    BAD(p.map[PAD_B] = PAD_BIT(PAD_L4));
    BAD(p.map[PAD_B] = PROFILE_NOTHING | A);
    BAD(p.map[PAD_HOME] = PROFILE_NOTHING);
    BAD(p.macro[1].steps = 33);
    BAD(p.macro[1].steps = 1);
    BAD(p.macro[1].steps = 3);
    BAD(p.macro[1].flags = 2);
    BAD(p.macro[1].reserved = 1);
    BAD(p.macro[0].flags = 1);
    BAD(p.step[1][0] = STEP(A, 10));
    BAD(p.step[1][0] = STEP(PAD_BIT(PAD_PR), 50));
#undef BAD
}

static bool set(uint8_t command, uint8_t profile, uint8_t block, const profile_t *p) {
    uint8_t in[PROFILE_REPORT_SIZE] = {PROFILE_REPORT_ID, command, profile, block};
    if (p != NULL) memcpy(&in[8], &((const uint8_t *)p)[(size_t)block * PROFILE_BLOCK], PROFILE_BLOCK);
    return profile_report_set(&r, profiles, in, sizeof in, &changed);
}

static bool stored(uint8_t profile, const profile_t *p) {
    bool same = true;
    for (uint8_t b = 0; b < PROFILE_BLOCKS; b++) {
        uint8_t out[PROFILE_REPORT_SIZE] = {0};
        CHECK(set(PROFILE_READ, profile, b, NULL) && profile_report_get(&r, profiles, out, sizeof out) == sizeof out);
        CHECK(out[0] == PROFILE_REPORT_ID && out[2] == profile && out[3] == b && out[4] == PROFILE_COUNT);
        same = same && memcmp(&out[8], &((const uint8_t *)p)[(size_t)b * PROFILE_BLOCK], PROFILE_BLOCK) == 0;
    }
    return same;
}

static void test_transfer(void) {
    profile_t p = example();
    for (uint32_t i = 0; i < PROFILE_COUNT; i++) profile_default(&profiles[i]);
    for (uint8_t b = 0; b < PROFILE_BLOCKS; b++) CHECK(set(PROFILE_WRITE, 2, b, &p));
    CHECK(!changed && !stored(2, &p));
    CHECK(set(PROFILE_COMMIT, 2, 0, NULL) && changed && r.result == PROFILE_DONE && stored(2, &p));
    changed = false;
    CHECK(!set(PROFILE_COMMIT, 2, 0, NULL) && r.result == PROFILE_REFUSED); /* nothing new was sent */
    p.left_dead_zone = 9;
    for (uint8_t b = 0; b < PROFILE_BLOCKS; b++) if (b != 7) CHECK(set(PROFILE_WRITE, 2, b, &p));
    CHECK(!set(PROFILE_WRITE, 1, 7, &p));
    CHECK(!set(PROFILE_COMMIT, 2, 0, NULL)); /* a block is missing */
    p.left_dead_zone = 99;
    for (uint8_t b = 0; b < PROFILE_BLOCKS; b++) CHECK(set(PROFILE_WRITE, 2, b, &p));
    CHECK(!set(PROFILE_COMMIT, 1, 0, NULL)); /* meant for another one */
    for (uint8_t b = 0; b < PROFILE_BLOCKS; b++) CHECK(set(PROFILE_WRITE, 2, b, &p));
    CHECK(!set(PROFILE_COMMIT, 2, 0, NULL) && !changed); /* not valid */
    p = example();
    CHECK(stored(2, &p));
    CHECK(!set(PROFILE_READ, PROFILE_COUNT, 0, NULL) && !set(PROFILE_READ, 0, 17, NULL) && !set(9, 0, 0, NULL));
    uint8_t out[PROFILE_REPORT_SIZE] = {PROFILE_REPORT_ID, PROFILE_READ};
    CHECK(!profile_report_set(&r, profiles, out, sizeof out - 1U, &changed) && !profile_report_set(&r, NULL, out, sizeof out, &changed));
    CHECK(profile_report_get(&r, profiles, out, sizeof out - 1U) == 0 && profile_report_get(&r, NULL, out, sizeof out) == 0);
}

static void test_macro(void) {
    const uint32_t r4 = PAD_BIT(PAD_R4), pl = PAD_BIT(PAD_PL);
    macro_t m = {0};
    profile_t p;
    profile_default(&p);
    p.macro[1].steps = 3;
    p.step[1][0] = STEP(A, 20);
    p.step[1][1] = STEP(0, 30);
    p.step[1][2] = STEP(B, 20);
    p.macro[2] = (macro_info_t){.steps = 1, .flags = MACRO_REPEAT};
    p.step[2][0] = STEP(B, 40);
    CHECK(profile_valid(&p));
    const uint32_t t = 0xFFFFFFF0U; /* the clock wraps */
    for (uint32_t i = 0; i < 200; i++) { /* once, though let go after 5 ms */
        const uint32_t want = i < 20 ? A : i < 50 ? 0 : i < 70 ? B : 0;
        CHECK(macro_update(&m, &p, i < 5 ? r4 : 0, t + i) == want);
    }
    m = (macro_t){0};
    for (uint32_t i = 0; i < 200; i++) CHECK(macro_update(&m, &p, pl, t + i) == B); /* repeats */
    CHECK(macro_update(&m, &p, 0, t + 200) == 0 && !m.playing);
    CHECK(macro_update(&m, &p, r4, t + 201) == A && macro_update(&m, &p, 0, t + 202) == A);
    CHECK(macro_update(&m, &p, r4, t + 203) == 0 && !m.playing); /* pressed again: stops */
    CHECK(macro_update(&m, &p, 0, t + 204) == 0 && macro_update(&m, &p, r4, t + 205) == A);
    CHECK(macro_update(&m, &p, r4 | pl, t + 206) == B); /* another one takes over */
    CHECK(macro_update(&m, &p, r4 | pl | PAD_BIT(PAD_L4), t + 207) == B); /* L4 has none */
}

int main(void) {
    test_layout();
    test_valid();
    test_transfer();
    test_macro();
    CHECK(asserts_hit == 0);
    return check_result();
}
