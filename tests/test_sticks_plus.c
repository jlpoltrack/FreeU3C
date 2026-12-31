/* Ultimate 3C+: stick units and the stock app's calibration records. */
#include "check.h"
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
    feed(0x4000, 0x4100, 0x3F00, 0x4000, 17);
    CHECK(in.lx == 0 && in.ly == 0 && in.rx == 0 && in.ry == 0 && s.cal[1][1] == 0x4100);
    feed(0x4000 + 0x1800, 0x4100, 0x3F00 - 0x1800, 0x4000, 1);
    CHECK(in.lx < -32700 && in.rx > 32700); /* a higher voltage is left or up */
    feed(0x4000, 0x4100 + 0x1800, 0x3F00, 0x4000 - 0x1800, 1);
    CHECK(in.ly < -32700 && in.ry > 32700);
}

static void put(uint8_t *record, uint32_t at, uint16_t v) {
    record[at] = (uint8_t)v;
    record[at + 1U] = (uint8_t)(v >> 8);
}

static uint16_t crc(const uint8_t *data, uint32_t len) {
    uint32_t c = 0xFFFFU;
    for (uint32_t i = 0; i < 8U * len; i++) {
        c ^= (i % 8U == 0U) ? data[i / 8U] : 0U;
        c = (c & 1U) != 0U ? (c >> 1) ^ 0xA001U : c >> 1;
    }
    return (uint16_t)c;
}

static void test_stick_record(void) {
    uint8_t r[STOCK_STICKS_SIZE] = {0};
    uint16_t cal[STICK_AXES][3] = {{0}};
    CHECK(crc((const uint8_t *)"123456789", 9) == 0x4B37U); /* the published check value of CRC-16/MODBUS */
    for (uint32_t i = 0; i < STICK_AXES; i++) {
        put(r, 6U * i, (uint16_t)(0x2800U + i));
        put(r, 6U * i + 2U, 0x4000);
        put(r, 6U * i + 4U, 0x5800);
    }
    CHECK(!sticks_from_stock(r, cal) && cal[0][0] == 0); /* no CRC */
    put(r, 24, crc(r, 24));
    CHECK(sticks_from_stock(r, cal) && cal[0][0] == 0x2800 && cal[3][0] == 0x2803 && cal[3][2] == 0x5800);
    put(r, 20, 0x5400); /* the last centre, too close to its maximum */
    put(r, 24, crc(r, 24));
    CHECK(!sticks_from_stock(r, cal));
}

static void test_trigger_record(void) {
    uint8_t r[STOCK_TRIGGERS_SIZE] = {0x00, 0x34, 0x00, 0x49, 0x00, 0x35, 0x00, 0x48};
    trigger_cal_t cal[2] = {{1, 2}, {3, 4}};
    CHECK(!triggers_from_stock(r, cal) && cal[0].min == 1);
    put(r, 8, crc(r, 8));
    CHECK(triggers_from_stock(r, cal) && cal[0].min == 0x3400 && cal[0].max == 0x4900 && cal[1].max == 0x4800);
    put(r, 6, 0x3600);
    put(r, 8, crc(r, 8));
    CHECK(!triggers_from_stock(r, cal) && cal[1].max == 0x4800);
}

int main(void) {
    profile_default(&profile);
    test_learning();
    test_stick_record();
    test_trigger_record();
    CHECK(asserts_hit == 0);
    return check_result();
}
