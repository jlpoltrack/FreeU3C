/* Gyro aiming, response curves. */
#include <stddef.h>

#include "check.h"
#include "gyro_aim.h"
#include "stick.h"

static profile_t p;

static pad_input_t aim(int16_t gx, int16_t gy, int16_t gz, int16_t rx, int16_t ry) {
    const motion_t m = {.gyro = {gx, gy, gz}};
    pad_input_t in = {.rx = rx, .ry = ry, .lx = 5};
    gyro_aim_apply(&p, &m, &in);
    CHECK(in.lx == 5 && (int64_t)in.rx * in.rx + (int64_t)in.ry * in.ry <= (int64_t)STICK_FULL * STICK_FULL + 70000);
    return in;
}

static void test_active(void) {
    const uint32_t pl = PAD_BIT(PAD_PL);
    profile_default(&p);
    CHECK(!gyro_aim_active(&p, pl) && !gyro_aim_active(&p, 0));
    p.gyro_buttons = pl;
    p.gyro_mode = GYRO_HELD;
    CHECK(gyro_aim_active(&p, pl | 1U) && !gyro_aim_active(&p, 1));
    p.gyro_mode = GYRO_UNLESS_HELD;
    CHECK(!gyro_aim_active(&p, pl) && gyro_aim_active(&p, 0));
    p.gyro_mode = GYRO_ALWAYS;
    CHECK(gyro_aim_active(&p, 0) && profile_valid(&p));
}

static void test_aim(void) {
    profile_default(&p);
    p.gyro_speed = 20; /* full stick at 200 degrees/s: 3280 counts */
    p.gyro_start = 0;
    CHECK(aim(0, 0, -1640, 0, 0).rx == STICK_FULL / 2 && aim(0, 0, 1640, 0, 0).rx == -(STICK_FULL / 2));
    CHECK(aim(0, 1640, 0, 0, 0).ry > 16000 && aim(0, 1640, 0, 0, 0).rx == 0);
    CHECK(aim(5000, 0, 0, 0, 0).rx == 0); /* tilting to the side does nothing */
    CHECK(aim(0, 0, INT16_MIN, 0, 0).rx == STICK_FULL && aim(0, 5, 5, 0, 0).rx == 0);
    CHECK(aim(0, INT16_MAX, INT16_MIN, STICK_FULL, STICK_FULL).rx > 23000);
    CHECK(aim(0, 0, -1640, -STICK_FULL / 2, 0).rx == 0); /* works against the stick too */
    p.gyro_start = 20;
    CHECK(aim(0, 0, -16, 0, 0).rx > 6500 && aim(0, 0, -16, 0, 0).rx < 7000 && aim(0, 0, -16, 1000, 0).rx < 1300);
    p.gyro_flags = GYRO_TILT | GYRO_INVERT_X | GYRO_INVERT_Y;
    CHECK(aim(1640, 0, 0, 0, 0).rx < -16000 && aim(0, 1640, 0, 0, 0).ry < -16000 && aim(0, 0, 3000, 0, 0).rx == 0);
}

static void test_curve(void) {
    CHECK(stick_curve(16384, 0) == 16384);
    for (int32_t c = -100; c <= 100; c += 10) {
        CHECK(stick_curve(0, (int8_t)c) == 0 && stick_curve(STICK_FULL, (int8_t)c) == STICK_FULL);
        int32_t last = 0;
        for (int32_t v = 0; v <= STICK_FULL; v += 100) {
            const int32_t out = stick_curve(v, (int8_t)c);
            CHECK(out >= last - 1 && out <= STICK_FULL && (c < 0 ? out >= v - 2 : out <= v + 2));
            last = out;
        }
    }
    CHECK(stick_curve(16384, 100) > 4000 && stick_curve(16384, 100) < 4200); /* an eighth */
    CHECK(stick_curve(16384, -100) > 28500 && stick_curve(16384, 50) > 10000 && stick_curve(16384, 50) < 10500);
}

int main(void) {
    test_active();
    test_aim();
    test_curve();
    CHECK(asserts_hit == 0);
    return check_result();
}
