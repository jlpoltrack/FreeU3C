/* Debounce, stick maths and the HID report. */
#include <stddef.h>
#include <stdlib.h>

#include "check.h"
#include "debounce.h"
#include "hid_report.h"
#include "stick.h"

static void test_debounce(void) {
    debounce_t d;
    CHECK(debounce_init(&d, 3));
    CHECK(debounce_update(&d, 1U) == 1U); /* reported at once */
    CHECK(debounce_update(&d, 0U) == 1U); /* bounce ignored for 3 ticks */
    CHECK(debounce_update(&d, 1U) == 1U);
    CHECK(debounce_update(&d, 0U) == 1U);
    CHECK(debounce_update(&d, 0U) == 0U);
    CHECK(debounce_update(&d, 0x80000000U) == 0x80000000U); /* buttons are independent */
}

static const stick_cal_t CAL = {{200, 2000, 3900, false}, {100, 2100, 4000, true}, 3000, 0};

static void test_stick_points(void) {
    stick_pos_t p = stick_apply(&CAL, 2000, 2100);
    CHECK(p.x == 0 && p.y == 0);
    p = stick_apply(&CAL, 3900, 2100);
    CHECK(p.x == STICK_FULL && p.y == 0);
    p = stick_apply(&CAL, 0, 2100); /* beyond the calibrated edge */
    CHECK(p.x == -STICK_FULL && p.y == 0);
    p = stick_apply(&CAL, 2000, 4095); /* inverted */
    CHECK(p.x == 0 && p.y == -STICK_FULL);
    p = stick_apply(&CAL, 2100, 2100); /* inside the dead zone */
    CHECK(p.x == 0 && p.y == 0);
    p = stick_apply(&CAL, 2176, 2100); /* just outside: starts near 0 */
    CHECK(p.x > 0 && p.x < 100);
}

static void test_stick_sweep(void) {
    int last = -STICK_FULL;
    for (uint16_t x = 0; x < 4096U; x++) {
        const stick_pos_t p = stick_apply(&CAL, x, 2100);
        CHECK(p.x >= last && p.y == 0);
        last = p.x;
    }
    for (uint16_t x = 0; x < 4096U; x += 63U) {
        for (uint16_t y = 0; y < 4096U; y += 63U) {
            const stick_pos_t p = stick_apply(&CAL, x, y);
            CHECK(p.x >= -STICK_FULL && p.y >= -STICK_FULL);
            CHECK((int64_t)p.x * p.x + (int64_t)p.y * p.y <= (int64_t)STICK_FULL * STICK_FULL + 70000);
        }
    }
}

static void test_stick_bad_cal(void) {
    const stick_cal_t blank = {{0xFFFF, 0xFFFF, 0xFFFF, false}, {0xFFFF, 0xFFFF, 0xFFFF, false}, 0xFFFF, 0};
    stick_cal_t c = CAL;
    CHECK(stick_cal_valid(&CAL));
    CHECK(!stick_cal_valid(&blank));
    c.dead_zone = STICK_FULL;
    CHECK(!stick_cal_valid(&c));
    c = CAL;
    c.x.max = c.x.centre;
    CHECK(!stick_cal_valid(&c));
    const stick_pos_t p = stick_apply(&blank, 0, 0);
    CHECK(p.x == 0 && p.y == 0);
}

static uint32_t hat_of(uint32_t buttons) {
    const pad_input_t in = {.buttons = buttons};
    uint8_t r[HID_REPORT_SIZE] = {0};
    CHECK(hid_report_build(&in, false, r, sizeof(r)) == HID_REPORT_SIZE);
    return (uint32_t)r[3] >> 4;
}

static void test_report(void) {
    const pad_input_t in = {PAD_BIT(PAD_A) | PAD_BIT(PAD_PR) | PAD_BIT(PAD_LEFT), -32767, 32767, 1, -1, 0, 0};
    const uint8_t want[HID_REPORT_SIZE] = {1, 0x02, 0x00, 0x62, 0x01, 0x80, 0xFF, 0x7F, 0x01, 0x00, 0xFF, 0xFF};
    uint8_t r[HID_REPORT_SIZE] = {0};
    CHECK(hid_report_build(&in, false, r, sizeof(r)) == HID_REPORT_SIZE);
    for (uint32_t i = 0; i < HID_REPORT_SIZE; i++) CHECK(r[i] == want[i]);
    const uint32_t up = PAD_BIT(PAD_UP);
    const uint32_t down = PAD_BIT(PAD_DOWN);
    const uint32_t left = PAD_BIT(PAD_LEFT);
    const uint32_t right = PAD_BIT(PAD_RIGHT);
    CHECK(hat_of(0) == 8U && hat_of(up) == 0U && hat_of(up | right) == 1U && hat_of(right) == 2U);
    CHECK(hat_of(right | down) == 3U && hat_of(down) == 4U && hat_of(down | left) == 5U);
    CHECK(hat_of(left | up) == 7U && hat_of(up | down) == 8U && hat_of(up | down | left) == 6U);
    uint8_t a[HID_REPORT_SIZE_ANALOG] = {0};
    const pad_input_t pulled = {.lt = 7, .rt = 255};
    CHECK(hid_report_build(&pulled, true, a, sizeof(a)) == HID_REPORT_SIZE_ANALOG && a[12] == 7 && a[13] == 255);
    CHECK(asserts_hit == 0);
    CHECK(hid_report_build(&in, false, r, HID_REPORT_SIZE - 1U) == 0U && asserts_hit == 1);
}

/* Walks the short items and adds up the input bits, so descriptor and report cannot drift apart. */
static void check_descriptor(const uint8_t *d, uint32_t len, uint32_t report) {
    uint32_t pos = 0;
    uint32_t bits = 0;
    uint32_t size = 0;
    uint32_t count = 0;
    while (pos < len) {
        const uint8_t item = d[pos];
        const uint32_t bytes = (item & 3U) == 3U ? 4U : (item & 3U);
        const uint32_t value = pos + 1U < len ? d[pos + 1U] : 0U;
        if ((item & 0xFCU) == 0x74U) size = value;
        if ((item & 0xFCU) == 0x94U) count = value;
        if ((item & 0xFCU) == 0x80U) bits += size * count;
        pos += 1U + bytes;
    }
    CHECK(pos == len && d[len - 1U] == 0xC0U);
    CHECK(bits == (report - 1U) * 8U);
}

int main(void) {
    test_debounce();
    test_stick_points();
    test_stick_sweep();
    test_stick_bad_cal();
    test_report();
    check_descriptor(hid_report_descriptor, HID_DESCRIPTOR_SIZE, HID_REPORT_SIZE);
    check_descriptor(hid_report_descriptor_analog, HID_DESCRIPTOR_SIZE_ANALOG, HID_REPORT_SIZE_ANALOG);
    return check_result();
}
