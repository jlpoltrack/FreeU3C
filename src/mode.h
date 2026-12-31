/* The controller types the pad can act as, each over USB and Bluetooth. This file is the only
 * interface the transports use; mode.c passes each call to the encoder for the current mode. */
#ifndef MODE_H
#define MODE_H

#include <stdbool.h>
#include <stdint.h>

#include "live.h"
#include "pad_input.h"
#include "profile.h"
#include "settings.h"

/* The numbers are saved: add new modes at the end. */
typedef enum { MODE_GENERIC, MODE_XBOX, MODE_SWITCH, MODE_DS4, MODE_ELITE, MODE_COUNT } pad_mode_t;
/* LINK_BT: Bluetooth Classic. LINK_24G: to an adapter, which acts as the pad over USB. */
typedef enum { LINK_USB, LINK_BT, LINK_LE, LINK_24G } pad_link_t;

typedef struct {
    int16_t accel[3]; /* about 4096 per g, in the axes the Switch uses */
    int16_t gyro[3];  /* about 16.4 per degree per second */
} motion_t;

typedef struct {
    pad_input_t in;
    motion_t motion;
    uint8_t battery_percent;
    uint8_t sensor; /* the motion sensor's imu_state_t << 4 | type, for tests */
    bool usb_power;
    uint32_t ms;
} pad_state_t;

#define PAD_REPORT_MAX 80U
#define USB_STICK_MS 4U /* generic and Xbox modes over USB: sticks at most this often, buttons at once */
typedef struct {
    uint8_t data[PAD_REPORT_MAX]; /* starts with the report ID, except for Xbox over USB, which has none */
    uint16_t len;
} pad_report_t;

/* What the host asked the pad to do. */
typedef struct {
    uint8_t rumble_strong, rumble_weak; /* 0..255 */
    uint32_t rumble_ms;                 /* stops by itself after this; 0 = when told */
    uint8_t player_lights;              /* bits 0..3 */
    uint32_t outputs;                   /* counts output reports: a host that went silent stops counting */
    bool lights_set;                    /* false until the host picks the lights */
    bool settings_changed;              /* the host wrote new settings: save them */
    bool profiles_changed;              /* the host replaced a profile: save it */
    bool live_wanted;                   /* the host asked for live values */
    bool enter_bootloader;              /* the host asked for the bootloader */
} pad_effects_t;

typedef struct {
    pad_mode_t mode;
    pad_link_t link;
    settings_t settings;
    profile_t *profiles; /* PROFILE_COUNT of them, for the web page; NULL = not offered */
    bool adapter;        /* acting for a pad over USB: generic mode offers no settings, only the way to the bootloader */
    bool idle;           /* an adapter without its pad: no gamepad either */
    pad_effects_t effects;
    live_t live; /* version 0 = not measured now */
    uint8_t address[6]; /* Bluetooth address, most significant byte first */
} mode_config_t;

typedef struct {
    const uint8_t *hid; /* HID report descriptor */
    uint16_t hid_len;
    uint16_t vid, pid, version;
    const char *name; /* at most 31 characters */
} mode_identity_t;

/* Resets the protocol state, as for a new connection. False for an unknown mode. */
bool mode_start(pad_mode_t mode, pad_link_t link) __attribute__((warn_unused_result));

/* What the pad acts as on a link: hosts know no Switch or DualShock 4 pad over Bluetooth LE, so there both are Xbox. */
pad_mode_t mode_on_link(pad_mode_t mode, pad_link_t link) __attribute__((warn_unused_result));

mode_identity_t mode_identity(pad_mode_t mode, pad_link_t link) __attribute__((warn_unused_result));

/* An adapter while its pad is off. */
mode_identity_t mode_idle_identity(void) __attribute__((warn_unused_result));

/* Builds the next report to send. False if there is nothing to send now. Call it only when the last
 * report has gone out: it assumes that what it returns is sent. */
bool mode_next_report(const mode_config_t *c, const pad_state_t *s, pad_report_t *out) __attribute__((warn_unused_result));

/* An output report, starting with its ID (Xbox over USB: the raw packet). */
/* Forgets what the last host set. What still has to be saved stays. */
void mode_reset_effects(mode_config_t *c);

void mode_output(mode_config_t *c, const uint8_t *data, uint32_t len);

/* Feature reports. The length returned includes the ID in out[0]; 0 = no such report. */
uint32_t mode_get_feature(mode_config_t *c, uint8_t id, uint8_t *out, uint32_t size)
    __attribute__((warn_unused_result));
bool mode_set_feature(mode_config_t *c, const uint8_t *data, uint32_t len) __attribute__((warn_unused_result));

#endif
