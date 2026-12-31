#include "settings.h"

#include <stddef.h>

#include "p10.h"
#include "pad_config.h"
#include "profile.h"

settings_t settings_default(void) {
    return (settings_t){.bt_report_ms = 8, .profile = 0, .profile_per_mode = true, .rumble_percent = 100};
}

static bool valid(const settings_t *s) {
    return s->bt_report_ms >= SETTINGS_BT_MS_MIN && s->bt_report_ms <= SETTINGS_BT_MS_MAX &&
           s->profile < PROFILE_COUNT && s->rumble_percent <= 100U;
}

bool settings_to_report(const settings_t *s, uint8_t *out, uint32_t size) {
    if (!P10_ASSERT(s != NULL && out != NULL && size >= SETTINGS_REPORT_SIZE)) return false;
    if (!P10_ASSERT(valid(s))) return false;
    const uint8_t report[SETTINGS_REPORT_SIZE] = {SETTINGS_REPORT_ID, SETTINGS_VERSION, s->bt_report_ms, s->profile,
                                                  s->profile_per_mode ? 1U : 0U, s->rumble_percent};
    for (uint32_t i = 0; i < SETTINGS_REPORT_SIZE; i++) out[i] = report[i];
    return true;
}

bool settings_from_report(settings_t *s, const uint8_t *in, uint32_t size) {
    if (!P10_ASSERT(s != NULL && in != NULL)) return false;
    if (size != SETTINGS_REPORT_SIZE || in[0] != SETTINGS_REPORT_ID || in[1] != SETTINGS_VERSION) return false;
    bool good = in[4] <= 1U;
    for (uint32_t i = SETTINGS_AT_FIRMWARE + 3U; i < SETTINGS_REPORT_SIZE; i++) good = good && in[i] == 0U;
    if (!good) return false;
    const settings_t wanted = {.bt_report_ms = in[2], .profile = in[3], .profile_per_mode = in[4] == 1U,
                               .rumble_percent = in[5]};
    if (!valid(&wanted)) return false;
    *s = wanted;
    return true;
}
