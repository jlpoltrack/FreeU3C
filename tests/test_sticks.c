/* Stick calibration, battery level and button holds. */
#include <string.h>

#include "battery.h"
#include "check.h"
#include "holds.h"
#include "stick.h"
#include "sticks.h"
#include "stock_cal.h"

static sticks_t s;
static profile_t profile;
static pad_input_t in;

static void feed(uint16_t lx, uint16_t ly, uint16_t rx, uint16_t ry, int n) {
    const uint16_t raw[STICK_AXES] = {lx, ly, rx, ry};
    for (int i = 0; i < n; i++) sticks_update(&s, raw, &profile, &in);
}

static void test_learning(void) {
    sticks_init(&s, NULL);
    feed(0xB00, 0xB10, 0xB20, 0xB30, 15);
    CHECK(in.lx == 0 && in.ry == 0);
    feed(0xB00, 0xB10, 0xB20, 0xB30, 2);
    CHECK(s.cal[0][1] == 0xB00 && s.cal[3][1] == 0xB30 && in.lx == 0);
    feed(0xB00 + 0x180, 0xB10, 0xB20, 0xB30, 1);
    CHECK(in.lx > 32700 && in.ly == 0); /* a higher voltage is right */
    feed(0xB00, 0xB10 + 0x180, 0xB20, 0xB30 + 0x180, 1);
    CHECK(in.ly < -32700 && in.ry > 32700); /* up on the left, down on the right */
    feed(0xD80, 0xB10, 0xB20, 0xB30, 3); /* past the range: a short spike changes nothing */
    CHECK(s.cal[0][2] == 0xC80);
    feed(0xD80, 0xB10, 0xB20, 0xB30, 1);
    CHECK(s.cal[0][2] == 0xD80);
    feed(0xFFE, 0xB10, 0xB20, 0xB30, 4);
    CHECK(s.cal[0][2] == 0xF80);
}

static void test_calibrate(void) {
    sticks_calibrate(&s);
    feed(0xB00, 0xB00, 0xB00, 0xB00, 16);
    feed(0x980, 0x980, 0x980, 0x980, 4);
    CHECK(in.lx == 0);
    sticks_t half = s;
    CHECK(!sticks_finish(&half) && half.learning && !half.calibrating); /* one side never reached */
    feed(0xC90, 0xC90, 0xC90, 0xC90, 4);
    CHECK(sticks_finish(&s) && !s.learning && s.cal[2][0] == 0x980 && s.cal[2][2] == 0xC90);
    CHECK(!sticks_finish(&s));
    sticks_t again;
    sticks_init(&again, (const uint16_t(*)[3])s.cal);
    s = again;
    feed(0xC90, 0xB00, 0xB00, 0xB00, 1);
    CHECK(in.lx > 32700);
}

static void test_stock(void) {
    uint8_t centres[32] = {0x68, 0x8A, 0x34, 0x01, 0x30, 0x0B, 0, 0, 0x20, 0x0B, 0, 0, 0x00, 0x0B, 0, 0, 0x10, 0x0B, 0, 0};
    uint8_t ranges[32] = {0x68, 0x8A, 0x34, 0x01};
    uint16_t cal[STICK_AXES][3];
    for (uint8_t i = 0; i < 4; i++) {
        ranges[4 + 4 * i] = i; /* minimum 0x900 + i, maximum 0xD00 + i */
        ranges[5 + 4 * i] = 9;
        ranges[6 + 4 * i] = i;
        ranges[7 + 4 * i] = 0xD;
    }
    CHECK(sticks_from_stock(centres, ranges, cal));
    CHECK(cal[0][0] == 0x902 && cal[0][1] == 0xB00 && cal[1][1] == 0xB10 && cal[2][1] == 0xB20 && cal[2][2] == 0xD01);
    CHECK(cal[3][1] == 0xB30 && cal[3][0] == 0x900);
    centres[5] = 0x0D; /* centre at the maximum */
    CHECK(!sticks_from_stock(centres, ranges, cal));
    centres[5] = 0x0B;
    ranges[0] = 0xFF;
    CHECK(!sticks_from_stock(centres, ranges, cal));
}

static void test_battery(void) {
    battery_t b = {0};
    CHECK(battery_percent(&b) == 50 && !battery_low(&b));
    battery_update(&b, 0, false); /* a failed reading */
    CHECK(b.mv == 0 && !battery_empty(&b));
    battery_update(&b, 3750, false);
    CHECK(battery_percent(&b) == 50);
    for (int i = 0; i < 9; i++) battery_update(&b, 3200, false);
    CHECK(!battery_empty(&b));
    battery_update(&b, 3400, false); /* recovers: counts again */
    for (int i = 0; i < 9; i++) battery_update(&b, 3200, false);
    CHECK(!battery_empty(&b));
    battery_update(&b, 3200, false);
    CHECK(battery_empty(&b) && battery_low(&b));
    battery_update(&b, 3200, true);
    CHECK(!battery_empty(&b));
    for (int i = 0; i < 100; i++) battery_update(&b, 4200, false);
    CHECK(battery_percent(&b) == 100);
}

static void test_holds(void) {
    hold_t h = {0};
    const uint32_t t = 0xFFFFFFF0U;
    CHECK(!hold_due(&h, 6, 6, 100, t) && !hold_due(&h, 7, 6, 100, t + 99) && hold_due(&h, 6, 6, 100, t + 100));
    CHECK(!hold_due(&h, 6, 6, 100, t + 300)); /* once per press */
    CHECK(!hold_due(&h, 2, 6, 100, t + 301) && !hold_due(&h, 6, 6, 100, t + 302) && hold_due(&h, 6, 6, 100, t + 402));
}

static void test_slow(void) {
    profile_t p;
    pad_input_t pos = {.lx = 1000, .ly = -1000, .rx = STICK_FULL, .ry = -STICK_FULL};
    profile_default(&p);
    sticks_slow(&p, 0xFFFFFFFFU, &pos);
    CHECK(pos.rx == STICK_FULL); /* no button chosen */
    p.slow_buttons = PAD_BIT(PAD_PL);
    p.slow_percent = 50;
    sticks_slow(&p, PAD_BIT(PAD_PR), &pos);
    CHECK(pos.rx == STICK_FULL);
    sticks_slow(&p, PAD_BIT(PAD_PL), &pos);
    CHECK(pos.rx == STICK_FULL / 2 && pos.ry == -(STICK_FULL / 2) && pos.lx == 1000);
    p.slow_flags = SLOW_LEFT;
    sticks_slow(&p, PAD_BIT(PAD_PL), &pos);
    CHECK(pos.lx == 500 && pos.ly == -500);
}

int main(void) {
    test_slow();
    profile_default(&profile);
    profile.left_dead_zone = profile.right_dead_zone = 5;
    test_learning();
    test_calibrate();
    test_stock();
    test_battery();
    test_holds();
    return check_result();
}
