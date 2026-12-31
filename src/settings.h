/* User settings and their HID feature report. web/settings.js holds the same layout: change both. */
#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdbool.h>
#include <stdint.h>

#define SETTINGS_REPORT_ID 2U
#define SETTINGS_REPORT_SIZE 17U /* ID, version, Bluetooth interval, profile, per mode (0 or 1), vibration, firmware version (3), 8 spare (0) */
#define SETTINGS_AT_FIRMWARE 6U /* major, minor, patch as the host reads them: all 0 before 0.1.0. Saved as 0, ignored when written */
#define SETTINGS_VERSION 4U
#define SETTINGS_BT_MS_MIN 5U
#define SETTINGS_BT_MS_MAX 50U

typedef struct {
    uint8_t bt_report_ms;     /* least time between stick-only reports: 8 normal, 20 (50 Hz) low power */
    uint8_t profile;          /* the one in use, from 0 */
    bool profile_per_mode;    /* each mode comes back with the profile it used last */
    uint8_t rumble_percent;   /* 0..100, of what the host asks for */
} settings_t;

settings_t settings_default(void) __attribute__((warn_unused_result));

bool settings_to_report(const settings_t *s, uint8_t *out, uint32_t size) __attribute__((warn_unused_result));

/* Leaves *s alone unless the whole report is valid. */
bool settings_from_report(settings_t *s, const uint8_t *in, uint32_t size) __attribute__((warn_unused_result));

#endif
