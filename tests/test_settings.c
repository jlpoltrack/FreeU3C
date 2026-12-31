/* Settings report and Bluetooth report pacing. */
#include <stddef.h>

#include "check.h"
#include "mode.h"
#include "pad_config.h"
#include "report_pacer.h"
#include "settings.h"

/* tests/test_web_settings.mjs checks the page against the same bytes. */
static const uint8_t LOW_POWER[SETTINGS_REPORT_SIZE] = {2, 4, 20, 1, 1, 60};

static void test_report(void) {
    settings_t s = settings_default();
    uint8_t out[SETTINGS_REPORT_SIZE] = {0};
    CHECK(settings_to_report(&s, out, sizeof(out)) && settings_from_report(&s, out, sizeof(out)));
    CHECK(settings_from_report(&s, LOW_POWER, sizeof(LOW_POWER)));
    CHECK(s.bt_report_ms == 20U && s.profile == 1U && s.profile_per_mode && s.rumble_percent == 60U);
    s.profile_per_mode = false;
    CHECK(settings_to_report(&s, out, sizeof(out)) && out[4] == 0U && settings_from_report(&s, out, sizeof(out)) && !s.profile_per_mode);
    s.profile_per_mode = true;
    CHECK(settings_to_report(&s, out, sizeof(out)));
    out[SETTINGS_AT_FIRMWARE + 1U] = 1; /* a host may send back what it read; it is not kept */
    CHECK(settings_from_report(&s, out, sizeof(out)) && settings_to_report(&s, out, sizeof(out)));
    for (uint32_t i = 0; i < SETTINGS_REPORT_SIZE; i++) CHECK(out[i] == LOW_POWER[i]);
}

static void test_bad_reports(void) {
    static const uint8_t bad[][2] = {{0, 1}, {1, 1}, {2, 4}, {2, 51}, {3, PAD_PROFILES}, {4, 2}, {5, 101}, {9, 1}, {16, 1}};
    settings_t s = settings_default();
    for (uint32_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        uint8_t r[SETTINGS_REPORT_SIZE];
        for (uint32_t k = 0; k < SETTINGS_REPORT_SIZE; k++) r[k] = LOW_POWER[k];
        r[bad[i][0]] = bad[i][1];
        CHECK(!settings_from_report(&s, r, sizeof(r)));
    }
    CHECK(!settings_from_report(&s, LOW_POWER, SETTINGS_REPORT_SIZE - 1U));
    CHECK(s.bt_report_ms == 8U && s.profile == 0U); /* unchanged */
}

static void test_pacer(void) {
    report_pacer_t p = {0};
    pad_input_t in = {0};
    const uint32_t t = 0xFFFFFFF0U; /* the clock wraps during this test */
    CHECK(report_pacer_due(&p, &in, t, 20) && !report_pacer_due(&p, &in, t + 100U, 20));
    in.lx = 1;
    CHECK(report_pacer_due(&p, &in, t + 100U, 20));
    in.lx = 2;
    CHECK(!report_pacer_due(&p, &in, t + 119U, 20));
    in.buttons = 1;
    CHECK(report_pacer_due(&p, &in, t + 119U, 20)); /* buttons do not wait, and take the sticks along */
    CHECK(!report_pacer_due(&p, &in, t + 200U, 20));
    uint32_t sent = 0;
    for (uint32_t ms = 0; ms < 1000U; ms++) {
        in.ry++;
        if (report_pacer_due(&p, &in, t + 300U + ms, 20)) sent++;
    }
    CHECK(sent == 50U);
}

/* Sticks at most every 4 ms over USB, a button at once, and the last position always. */
static void test_usb_pace(void) {
    report_pacer_t p = {0};
    pad_input_t in = {0};
    uint32_t sent = 0;
    for (uint32_t ms = 0; ms < 1000U; ms++) {
        in.lx++;
        if (report_pacer_due(&p, &in, ms, USB_STICK_MS)) sent++;
    }
    CHECK(sent == 250U);
    in.lx = 0;
    CHECK(!report_pacer_due(&p, &in, 999, USB_STICK_MS)); /* the last went at 996 */
    in.buttons = PAD_BIT(PAD_UP);
    CHECK(report_pacer_due(&p, &in, 999, USB_STICK_MS));
    in.buttons = PAD_BIT(PAD_ZL);
    in.rx = 7;
    CHECK(report_pacer_due(&p, &in, 1000, USB_STICK_MS));
    in.rx = 0;
    CHECK(!report_pacer_due(&p, &in, 1003, USB_STICK_MS) && report_pacer_due(&p, &in, 1004, USB_STICK_MS) && p.sent.rx == 0);
}

int main(void) {
    test_report();
    test_bad_reports();
    test_pacer();
    test_usb_pace();
    CHECK(asserts_hit == 0);
    return check_result();
}
