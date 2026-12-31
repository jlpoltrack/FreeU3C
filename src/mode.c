#include "mode.h"

#include <stddef.h>

#include "bytes.h"
#include "hid_report.h"
#include "mode_ds4.h"
#include "mode_switch.h"
#include "mode_xbox.h"
#include "p10.h"
#include "pad_config.h"
#include "profile_report.h"
#include "version.h"

typedef struct {
    report_pacer_t generic;
    profile_report_t profile;
    mode_xbox_t xbox;
    mode_switch_t sw;
    mode_ds4_t ds4;
} mode_state_t;

static mode_state_t state;

bool mode_start(pad_mode_t mode, pad_link_t link) {
    if (!P10_ASSERT(mode < MODE_COUNT)) return false;
    state = (mode_state_t){0};
    switch_start(&state.sw, link);
    return true;
}

pad_mode_t mode_on_link(pad_mode_t mode, pad_link_t link) {
    return link == LINK_LE && (mode == MODE_SWITCH || mode == MODE_DS4) ? MODE_XBOX : mode;
}

/* The IDs are those of an Xbox Series pad and an Elite Series 2 with their Bluetooth LE firmware. */
static mode_identity_t xbox_le_identity(bool elite) {
    if (elite) return (mode_identity_t){elite_le_descriptor, elite_le_descriptor_len, 0x045E, 0x0B22, 0x0523, "Xbox Wireless Controller"};
    return (mode_identity_t){xbox_le_descriptor, xbox_le_descriptor_len, 0x045E, 0x0B13, 0x0523, "Xbox Wireless Controller"};
}

/* The Xbox, Switch and DualShock 4 modes need IDs that hosts know, which are not ours. They stay (owner): 8BitDo's own firmware uses
 * them too, all but 045E:0B05. 1209:0001 is pid.codes' ID for private testing. */
mode_identity_t mode_identity(pad_mode_t mode, pad_link_t link) {
    const bool usb = link == LINK_USB;
    switch (mode_on_link(mode, link)) {
        case MODE_XBOX:
        case MODE_ELITE:
            if (usb) return (mode_identity_t){NULL, 0, 0x2DC8, 0x310B, 0x0100, PAD_NAME " Xbox"};
            if (link == LINK_LE) return xbox_le_identity(mode == MODE_ELITE);
            if (mode == MODE_ELITE) {
                return (mode_identity_t){elite_bt_descriptor, elite_bt_descriptor_len, 0x045E, 0x0B05, 0x0903,
                                         "Xbox Elite Wireless Controller"};
            }
            return (mode_identity_t){xbox_bt_descriptor, xbox_bt_descriptor_len, 0x045E, 0x02E0, 0x0903,
                                     "Xbox Wireless Controller"};
        case MODE_SWITCH:
            return (mode_identity_t){usb ? switch_usb_descriptor : switch_bt_descriptor,
                                     usb ? switch_usb_descriptor_len : switch_bt_descriptor_len, 0x057E, 0x2009,
                                     usb ? 0x0200 : 0x0001, "Pro Controller"};
        case MODE_DS4:
            return (mode_identity_t){usb ? ds4_usb_descriptor : ds4_bt_descriptor,
                                     usb ? ds4_usb_descriptor_len : ds4_bt_descriptor_len, 0x054C, 0x05C4, 0x0100,
                                     "Wireless Controller"};
        case MODE_GENERIC:
        case MODE_COUNT:
        default:
            return (mode_identity_t){PAD_ANALOG_TRIGGERS ? hid_report_descriptor_analog : hid_report_descriptor,
                                     PAD_ANALOG_TRIGGERS ? HID_DESCRIPTOR_SIZE_ANALOG : HID_DESCRIPTOR_SIZE, 0x1209, 0x0001,
                                     0x0100, PAD_NAME};
    }
}

/* With an ID of its own, as hosts remember what a device was. */
mode_identity_t mode_idle_identity(void) {
    return (mode_identity_t){hid_idle_descriptor, hid_idle_descriptor_len, 0x1209, 0x0002, 0x0100, PAD_NAME " adapter"};
}

static bool generic_next_report(const mode_config_t *c, const pad_state_t *s, pad_report_t *out) {
    const uint32_t interval = c->link == LINK_USB ? USB_STICK_MS : c->settings.bt_report_ms;
    if (!report_pacer_due(&state.generic, &s->in, s->ms, interval)) return false;
    out->len = hid_report_build(&s->in, PAD_ANALOG_TRIGGERS, out->data, PAD_REPORT_MAX);
    return out->len != 0U;
}

bool mode_next_report(const mode_config_t *c, const pad_state_t *s, pad_report_t *out) {
    if (!P10_ASSERT(c != NULL && s != NULL && out != NULL) || c->idle) return false;
    switch (mode_on_link(c->mode, c->link)) {
        case MODE_GENERIC: return generic_next_report(c, s, out);
        case MODE_XBOX:
        case MODE_ELITE: return xbox_next_report(&state.xbox, c, s, out);
        case MODE_SWITCH: return switch_next_report(&state.sw, c, s, out);
        case MODE_DS4: return ds4_next_report(&state.ds4, c, s, out);
        case MODE_COUNT:
        default: return false;
    }
}

void mode_reset_effects(mode_config_t *c) {
    if (!P10_ASSERT(c != NULL)) return;
    c->effects = (pad_effects_t){.settings_changed = c->effects.settings_changed,
                                 .profiles_changed = c->effects.profiles_changed};
}

void mode_output(mode_config_t *c, const uint8_t *data, uint32_t len) {
    if (!P10_ASSERT(c != NULL && data != NULL) || len == 0U || c->idle) return;
    c->effects.outputs++;
    switch (mode_on_link(c->mode, c->link)) {
        case MODE_XBOX:
        case MODE_ELITE: xbox_output(c, data, len); break;
        case MODE_SWITCH: switch_output(&state.sw, c, data, len); break;
        case MODE_DS4: ds4_output(&state.ds4, c, data, len); break;
        case MODE_GENERIC:
        case MODE_COUNT:
        default: break; /* no output reports */
    }
}

uint32_t mode_get_feature(mode_config_t *c, uint8_t id, uint8_t *out, uint32_t size) {
    if (!P10_ASSERT(c != NULL && out != NULL) || c->idle) return 0;
    if (mode_on_link(c->mode, c->link) == MODE_DS4) return ds4_get_feature(&state.ds4, c, id, out, size);
    if (c->mode == MODE_GENERIC && c->adapter) return 0;
    if (c->mode == MODE_GENERIC && id == PROFILE_REPORT_ID) return profile_report_get(&state.profile, c->profiles, out, size);
    if (c->mode == MODE_GENERIC && id == LIVE_REPORT_ID) {
        if (size < LIVE_REPORT_SIZE) return 0;
        c->effects.live_wanted = true;
        out[0] = LIVE_REPORT_ID;
        copy_bytes(&out[1], (const uint8_t *)&c->live, LIVE_SIZE);
        return LIVE_REPORT_SIZE;
    }
    if (c->mode != MODE_GENERIC || id != SETTINGS_REPORT_ID || size < SETTINGS_REPORT_SIZE) return 0;
    if (!settings_to_report(&c->settings, out, size)) return 0;
    out[SETTINGS_AT_FIRMWARE] = VERSION_MAJOR;
    out[SETTINGS_AT_FIRMWARE + 1U] = VERSION_MINOR;
    out[SETTINGS_AT_FIRMWARE + 2U] = VERSION_PATCH;
    return SETTINGS_REPORT_SIZE;
}

bool mode_set_feature(mode_config_t *c, const uint8_t *data, uint32_t len) {
    static const uint8_t boot[BOOT_REPORT_SIZE] = {BOOT_REPORT_ID, 'B', 'O', 'O', 'T', 0, 0, 0};
    if (!P10_ASSERT(c != NULL && data != NULL)) return false;
    if (c->mode != MODE_GENERIC && !c->idle) return c->mode == MODE_DS4; /* a DualShock 4 host may set things we ignore */
    if (len == BOOT_REPORT_SIZE && data[0] == BOOT_REPORT_ID) {
        bool same = true;
        for (uint32_t i = 0; i < BOOT_REPORT_SIZE; i++) same = same && data[i] == boot[i];
        c->effects.enter_bootloader = c->effects.enter_bootloader || same;
        return same;
    }
    if (c->adapter) return false;
    if (len > 0U && data[0] == PROFILE_REPORT_ID) {
        return profile_report_set(&state.profile, c->profiles, data, len, &c->effects.profiles_changed);
    }
    if (!settings_from_report(&c->settings, data, len)) return false;
    c->effects.settings_changed = true;
    return true;
}
