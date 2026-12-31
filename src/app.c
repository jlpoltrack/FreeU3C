#include "app.h"

#include <stddef.h>

#include "adc.h"
#include "battery.h"
#include "board.h"
#include "bt.h"
#include "debounce.h"
#include "extras.h"
#include "gyro_aim.h"
#include "holds.h"
#include "identity.h"
#include "imu.h"
#include "lights.h"
#include "mode.h"
#include "p10.h"
#include "profile.h"
#include "radio.h"
#include "recovery.h"
#include "rumble.h"
#include "soc.h"
#include "stages.h"
#include "sticks.h"
#include "store.h"
#include "triggers.h"
#include "usb_link.h"

#define DEBOUNCE_MS 5U
#define OFF_HOLD_MS 3000U
#define SOFT_OFF_MS 10000U
#define ON_HOLD_MS 100U /* Home, when the chip is still powered: time for a mode key pressed a little later */
/* These times and buttons are from 8BitDo's manual. */
#define PAIR_HOLD_MS 3000U
#define CALIBRATE_HOLD_MS 8000U
#define CALIBRATE_SAVE_MS 50U
#define CALIBRATE_LIMIT_MS 60000U
#define POWER_HOLD_MS 5000U
#define IDLE_CONNECTED_MS 900000U
#define IDLE_ALONE_MS 60000U
#define IDLE_LOST_MS 10000U /* the host went away: off soon, unless the pad is used again */
#define USB_WAIT_MS 2000U /* without a USB host for this long, use Bluetooth */
#define SWITCH_MS 200U    /* the switch on the back must rest this long */
#define SAVE_DELAY_MS 1000U
#define BATTERY_MS 1000U
#define LIVE_TEMP_MS 1000U
#define RUMBLE_LIMIT_MS 10000U
#define SHOW_MS 1500U /* a profile's or device's light blinks for this long after a switch */
#define SHOW_BLINK_MS 100U
#define BUZZ_LEVEL 200U
#define BUZZ_TRY_MS 300U   /* to feel a new vibration strength */
#define BUZZ_LOW_MS 800U   /* the battery is nearly empty */
#define BATTERY_WARN_PERCENT 5U
#define RADIO_TRIES 3U
#define STICK_IDLE 4000 /* stick movement that counts as use */
#define CALIBRATE_BUTTONS (PAD_BIT(PAD_L) | PAD_BIT(PAD_R) | PAD_BIT(PAD_MINUS) | PAD_BIT(PAD_PLUS))

#ifndef TRIAL_LIMIT_MS /* P10: set by the build */
#define TRIAL_LIMIT_MS UINT32_MAX /* no limit: only the trial image has one */
#endif
#define TRIAL_ALONE_MS 300000U

typedef struct {
    saved_t saved;
    bool save_due, save_failed;
    bool running; /* started once */
    bool held;    /* the pad holds its own power */
    uint32_t start_ms;
    uint32_t save_ms;
    mode_config_t config;
    pad_link_t wireless; /* until the next restart */
    uint32_t wireless_ms; /* last time the switch agreed */
    pad_state_t state;
    debounce_t debounce;
    extras_t extras;
    uint8_t profile; /* the one that runs */
    uint32_t show_ms; /* since when a light blinks */
    uint8_t show;     /* lights to blink: the profile or device just chosen. 0 = none */
    uint32_t buzz_ms, buzz_length; /* our own vibration; length 0 = none */
    bool battery_warned;
    uint32_t sent_buttons; /* after mapping and turbo */
    sticks_t sticks;
    imu_t imu;
    bool imu_started;
    battery_t battery;
    bool bt_on;
    bool linked, lost;  /* a host was there at the last tick; it went away and the pad was not used since */
    uint32_t lost_ms;
    bool usb_power;
    bool live; /* a host watches the live values */
    uint32_t live_ms, live_temp_ms, tick_ms;
    uint32_t usb_ms;  /* last time a USB host was there */
    uint32_t used_ms; /* last time the pad was used */
    uint32_t motion_ms, battery_ms, calibrate_ms;
    uint32_t outputs, output_ms; /* output reports seen, and when the last one came */
    hold_t off, pair, calibrate, calibrate_save;
    bool home_free; /* Home was up since the start: the press that switched the pad on doesn't switch it off again */
    bool calibrate_released;
    bool was_active; /* a host was connected at the last tick */
    uint32_t met_ms; /* last time any host was there, for trial_over */
} app_t;

static app_t app;

/* Time passed, or 0 if then is later: a step that takes long can set a time newer than this tick's. */
static uint32_t since(uint32_t now, uint32_t then) {
    const uint32_t passed = now - then;
    return passed > (uint32_t)INT32_MAX ? 0U : passed;
}

/* The trial image goes back to the bootloader by itself, so that nobody has to be at the pad if USB or the way there fails. */
static bool trial_over(uint32_t now) {
    return TRIAL_LIMIT_MS != UINT32_MAX && (now >= TRIAL_LIMIT_MS || since(now, app.met_ms) >= TRIAL_ALONE_MS);
}

static profile_t *profile(void) {
    return &app.saved.pages.profiles[app.profile < PROFILE_COUNT ? app.profile : 0U];
}

static bool sends_motion(void) {
    const pad_mode_t mode = mode_on_link(app.config.mode, app.config.link);
    return mode == MODE_SWITCH || mode == MODE_DS4;
}

static bool uses_motion(void) {
    return app.live || sends_motion() || profile()->gyro_mode != (uint8_t)GYRO_OFF;
}

static void show_light(uint32_t which, uint32_t now) {
    app.show = (uint8_t)(1U << which);
    app.show_ms = now;
}

static void buzz(uint32_t length, uint32_t now) {
    app.buzz_ms = now;
    app.buzz_length = length;
}

/* The pairing in use: one for the adapter, or for the current device and mode. */
static uint8_t *pairing_slot(void) {
    if (app.wireless == LINK_24G) return app.saved.adapter;
    return app.saved.pages.pairing[app.saved.device][mode_on_link(app.config.mode, app.wireless)];
}

static void save_soon(void) {
    app.save_due = true;
    app.save_ms = soc_millis();
}

/* (Re)starts the radio. USB may depend on it, so it is stopped meanwhile. */
static void start_radio(void) {
    usb_link_stop();
    for (uint32_t i = 0; i < RADIO_TRIES; i++) {
        soc_watchdog_kick();
        if (radio_start()) return;
    }
    if (app.running) soc_reset(); /* it worked before, so it should again */
    stage_stop(STOP_RADIO);
    recovery_enter(false); /* nothing works without it */
}

static void start_bluetooth(bool new_host) {
    app.config.link = app.wireless;
    mode_reset_effects(&app.config);
    const uint8_t *pairing = new_host ? NULL : pairing_slot();
    app.bt_on = bt_start(&app.config, pairing, soc_millis());
    app.used_ms = soc_millis();
}

static void start_usb(void) {
    app.usb_power = board_usb_power();
    app.usb_ms = soc_millis();
    if (app.usb_power && !usb_link_start(&app.config)) app.usb_power = false; /* tried again next tick */
}

static void stop_links(void) {
    rumble_set(0, 0);
    if (app.bt_on) {
        bt_stop();
        soc_delay_ms(50); /* for the disconnect to reach the host */
    }
    app.bt_on = false;
    usb_link_stop();
}

static void __attribute__((noreturn)) enter_bootloader(void) {
    stop_links();
    recovery_enter(true);
}

/* On battery the 3C stays powered for SOFT_OFF_MS more: its motion sensor stays silent if it gets power back after a few seconds
 * without. Not if it is silent already, as only a real off cures that. After a tap of Home too short to start the pad nobody has
 * asked the sensor yet, and it has just got power: so then too, on a pad known to have one. */
static bool stays_powered(stop_t why, uint32_t off_ms) {
    const bool sensor = app.imu_started ? app.imu.state == IMU_READY : PAD_MOTION_SENSOR;
    return why != STOP_BATTERY && sensor && !board_usb_power() && soc_millis() - off_ms < SOFT_OFF_MS;
}

/* Off, but USB may keep the chip powered: then only show the charging, and start again on Home. A cable that comes now starts it
 * too, as it does from a real off. */
static void __attribute__((noreturn)) switch_off(stop_t why) {
    const lights_t dark = {0};
    bool cable = board_usb_power(); /* already in: stays off, so no loop of restarts */
    stage_stop(why);
    if (app.save_due) app.save_due = !store_save(&app.saved);
    lights_show(&dark, 0);
    stop_links();
    const uint32_t off_ms = soc_millis();
    bool powered = true;
    bool released = false;
    hold_t on = {0};
    for (;;) {
        const uint32_t now = soc_millis();
        soc_watchdog_kick();
        bt_idle();
        if (!cable && board_usb_power()) soc_reset(); /* a whole start: L + R, mode keys */
        cable = board_usb_power();
        if (powered && !stays_powered(why, off_ms)) {
            board_power_off();
            powered = false;
        }
        const uint32_t b = board_buttons();
        if (released && hold_due(&on, b, PAD_BIT(PAD_HOME), ON_HOLD_MS, now)) soc_reset();
        /* cppcheck-suppress knownConditionTrueFalse ; true only in the trial image */
        if (trial_over(now)) recovery_enter(false);
        released = released || (b & PAD_BIT(PAD_HOME)) == 0U;
        const lights_t l = {.charging = board_usb_power() && !board_charged()};
        lights_show(&l, now);
        soc_sleep(now);
    }
}

static pad_mode_t chosen_mode(uint32_t buttons, uint8_t last) {
    if ((buttons & PAD_BIT(PRINTED_B)) != 0U) return MODE_GENERIC;
    if ((buttons & PAD_BIT(PRINTED_X)) != 0U) return (buttons & PAD_BIT(PAD_R)) != 0U ? MODE_XBOX : MODE_ELITE;
    if ((buttons & PAD_BIT(PRINTED_A)) != 0U) return MODE_DS4;
    if ((buttons & PAD_BIT(PRINTED_Y)) != 0U) return MODE_SWITCH;
    return last < (uint8_t)MODE_COUNT ? (pad_mode_t)last : PAD_FIRST_MODE;
}

/* The device chosen by a D-pad direction held at power-on, or DEVICE_COUNT. */
static uint32_t chosen_device(uint32_t buttons) {
    static const uint8_t direction[DEVICE_COUNT] = {PAD_UP, PAD_RIGHT, PAD_DOWN, PAD_LEFT};
    uint32_t device = 0;
    while (device < DEVICE_COUNT && (buttons & PAD_BIT(direction[device])) == 0U) device++;
    return device;
}

/* Settles the device and the mode, and remembers them. */
static void choose(uint32_t buttons) {
    saved_t *s = &app.saved;
    const uint8_t before = s->device;
    const uint32_t device = chosen_device(buttons);
    if (device < DEVICE_COUNT) {
        s->device = (uint8_t)device;
        show_light(device, soc_millis());
    }
    app.config.mode = chosen_mode(buttons, s->device_mode[s->device]);
    if (s->device != before || s->device_mode[s->device] != (uint8_t)app.config.mode) save_soon();
    s->device_mode[s->device] = (uint8_t)app.config.mode;
    identity_address(mode_on_link(app.config.mode, app.wireless), s->device, app.config.address);
}

static void load_sticks(void) {
    uint16_t factory[STICK_AXES][3];
    if (app.saved.stick_cal_valid) sticks_init(&app.sticks, app.saved.stick_cal);
    else if (identity_stick_cal(factory)) sticks_init(&app.sticks, factory);
    else sticks_init(&app.sticks, NULL);
}

void app_init(uint32_t buttons) {
    app = (app_t){0};
    app.wireless = radio_link();
    stage_done(STAGE_START);
    if (!store_load(&app.saved)) app.save_due = false; /* nothing saved yet: defaults */
    stage_done(STAGE_FLASH_READ);
    choose(buttons);
    app.config.settings = app.saved.settings;
    (void)P10_ASSERT(debounce_init(&app.debounce, DEBOUNCE_MS));
    app.config.profiles = app.saved.pages.profiles;
    if (app.config.settings.profile_per_mode) app.config.settings.profile = app.saved.mode_profile[app.config.mode];
    app.profile = app.config.settings.profile;
    extras_start(&app.extras, profile());
    load_sticks();
    stage_done(STAGE_CHIP_READ);
    start_radio();
    stage_done(STAGE_RADIO);
    adc_init();
    stage_done(STAGE_ADC);
    /* On battery only a held Home key starts the pad: not a short touch in a bag. */
    if (!board_usb_power() && (board_buttons() & PAD_BIT(PAD_HOME)) == 0U) switch_off(STOP_HOME);
    start_usb();
    stage_done(STAGE_USB);
    if (!app.usb_power) start_bluetooth(false);
    app.used_ms = soc_millis();
    app.start_ms = app.used_ms;
    app.wireless_ms = app.used_ms;
    app.running = true;
}

static bool link_active(void) {
    return usb_link_active() || (app.bt_on && bt_state() == BT_CONNECTED);
}

static void read_motion(uint32_t now) {
    if (!app.imu_started) {
        app.imu_started = true;
        imu_init(&app.imu, now);
    }
    /* Found and set up at every start, as in the stock app, needed or not. */
    if (app.imu.state != IMU_READY || uses_motion()) imu_task(&app.imu, now);
    app.state.sensor = (uint8_t)((uint32_t)app.imu.state << 4 | app.imu.type);
    const uint32_t every = app.config.link == LINK_USB ? 4U : 8U;
    if (!uses_motion() || !link_active()) return;
    if (since(now, app.motion_ms) + 1U >= every) imu_begin(&app.imu); /* it is there by the next pass */
    if (since(now, app.motion_ms) < every) return;
    app.motion_ms = now;
    imu_read(&app.imu, &app.state.motion);
}

static void read_inputs(uint32_t now) {
    static const adc_input_t inputs[STICK_AXES] = {ADC_LEFT_X, ADC_LEFT_Y, ADC_RIGHT_X, ADC_RIGHT_Y};
    uint16_t raw[STICK_AXES];
    const pad_input_t before = app.state.in;
    pad_input_t *in = &app.state.in;
    app.state.ms = now;
    uint8_t level[2];
    adc_triggers(level);
    in->buttons = debounce_update(&app.debounce, board_buttons() | triggers_buttons(level));
    app.sent_buttons = extras_update(&app.extras, profile(), in->buttons, now);
    triggers_apply(profile(), level, in->buttons, app.sent_buttons, in);
    for (uint32_t i = 0; i < STICK_AXES; i++) raw[i] = adc_read(inputs[i]);
    for (uint32_t i = 0; i < STICK_AXES; i++) app.config.live.raw[i] = raw[i];
    sticks_update(&app.sticks, raw, profile(), in);
    const bool stick_used = in->lx > STICK_IDLE || in->lx < -STICK_IDLE || in->ly > STICK_IDLE || in->ly < -STICK_IDLE ||
                            in->rx > STICK_IDLE || in->rx < -STICK_IDLE || in->ry > STICK_IDLE || in->ry < -STICK_IDLE;
    if (in->buttons != before.buttons || stick_used) app.used_ms = now;
    if ((in->buttons & ~before.buttons) != 0U) usb_link_wake_host();
    read_motion(now);
    /* A Switch or a DualShock 4 host gets the motion itself. */
    const bool can_aim = !sends_motion() && !app.sticks.calibrating && app.imu.state == IMU_READY;
    if (can_aim && gyro_aim_active(profile(), in->buttons)) gyro_aim_apply(profile(), &app.state.motion, in);
    sticks_slow(profile(), in->buttons, in);
}

static void read_battery(uint32_t now) {
    if (since(now, app.battery_ms) < BATTERY_MS) return;
    app.battery_ms = now;
    battery_update(&app.battery, adc_battery_mv(adc_read(ADC_BATTERY)), app.usb_power);
    app.state.battery_percent = battery_percent(&app.battery);
    if (app.usb_power) app.battery_warned = false;
    else if (!app.battery_warned && app.state.battery_percent <= BATTERY_WARN_PERCENT) {
        app.battery_warned = true;
        buzz(BUZZ_LOW_MS, now);
    }
}

/* Uses USB while a host has set the pad up, and Bluetooth otherwise. */
static void run_links(uint32_t now) {
    const bool power = board_usb_power();
    if (power != app.usb_power) {
        usb_link_stop();
        start_usb();
    }
    app.state.usb_power = app.usb_power;
    pad_state_t sent = app.state;
    sent.in.buttons = app.sent_buttons;
    usb_link_task(&sent);
    if (usb_link_mounted()) {
        app.usb_ms = now;
        if (app.bt_on) bt_stop();
        app.bt_on = false;
        bt_idle();
        return;
    }
    if (!app.bt_on && (!app.usb_power || since(now, app.usb_ms) >= USB_WAIT_MS)) {
        /* The radio may have run for hours for USB only: start it afresh, as the stock app does. */
        start_radio();
        start_bluetooth(false);
        start_usb();
        return;
    }
    if (!app.bt_on) return;
    bt_task(&app.config, &sent);
    if (bt_take_pairing(pairing_slot())) save_soon();
    if (bt_state() == BT_FAILED) {
        start_radio();
        start_bluetooth(false);
        start_usb();
    }
}

static void run_motors(uint32_t now) {
    const pad_effects_t *e = &app.config.effects;
    const uint32_t limit = e->rumble_ms != 0U && e->rumble_ms < RUMBLE_LIMIT_MS ? e->rumble_ms : RUMBLE_LIMIT_MS;
    const bool on = link_active() && since(now, app.output_ms) < limit;
    uint32_t strong = on ? e->rumble_strong : 0U;
    uint32_t weak = on ? e->rumble_weak : 0U;
    if (app.buzz_length != 0U) {
        strong = BUZZ_LEVEL;
        weak = BUZZ_LEVEL;
        if (since(now, app.buzz_ms) >= app.buzz_length) app.buzz_length = 0;
    }
    const uint32_t percent = app.config.settings.rumble_percent;
    rumble_set((uint8_t)(strong * percent / 100U), (uint8_t)(weak * percent / 100U));
}

static void run_effects(uint32_t now) {
    const pad_effects_t *e = &app.config.effects;
    if (e->outputs != app.outputs) {
        app.outputs = e->outputs;
        app.output_ms = now;
    }
    run_motors(now);
    if (e->enter_bootloader) enter_bootloader();
}

/* Switching "per mode" on starts every mode with the profile now in use. */
static void keep_settings(uint32_t now) {
    const settings_t *s = &app.config.settings;
    if (s->rumble_percent != app.saved.settings.rumble_percent) buzz(BUZZ_TRY_MS, now);
    const bool all = s->profile_per_mode && !app.saved.settings.profile_per_mode;
    for (uint32_t i = 0; i < (uint32_t)MODE_COUNT; i++) {
        if (all || i == (uint32_t)app.config.mode) app.saved.mode_profile[i] = s->profile;
    }
    app.saved.settings = *s;
}

/* Changes to the settings and profiles, made by the web page or on the pad. */
static void run_changes(uint32_t now) {
    pad_effects_t *e = &app.config.effects;
    const bool active = link_active();
    bool restart = e->profiles_changed || (app.was_active && !active);
    bool save = e->settings_changed || e->profiles_changed || app.extras.map_changed;
    app.was_active = active;
    if (app.extras.profile_step != 0) {
        const uint32_t step = app.extras.profile_step < 0 ? PROFILE_COUNT - 1U : 1U;
        app.config.settings.profile = (uint8_t)((app.profile + step) % PROFILE_COUNT);
        show_light(app.config.settings.profile, now);
        save = true;
    }
    if (app.config.settings.profile != app.profile) {
        app.profile = app.config.settings.profile;
        restart = true;
    }
    if (restart) extras_start(&app.extras, profile());
    e->settings_changed = false;
    e->profiles_changed = false;
    app.extras.map_changed = false;
    app.extras.profile_step = 0;
    if (!save) return;
    keep_settings(now);
    save_soon();
}

static void set_live(void) {
    live_t *l = &app.config.live;
    const pad_input_t *in = &app.state.in;
    const motion_t *m = &app.state.motion;
    l->version = LIVE_VERSION;
    l->flags = (uint8_t)((app.usb_power ? LIVE_USB_POWER : 0U) | (app.usb_power && board_charged() ? LIVE_CHARGED : 0U) |
                         (usb_link_mounted() ? LIVE_USB_HOST : 0U) | (app.extras.in_use ? LIVE_PLAYING : 0U) |
                         (app.save_failed ? LIVE_SAVE_FAILED : 0U) | PAD_LIVE_FLAGS);
    l->sensor = app.imu.state == IMU_READY ? (uint8_t)(app.imu.type + 1U) : 0U;
    l->bluetooth = app.bt_on ? (uint8_t)((uint32_t)bt_state() + 1U) : 0U;
    l->ms = app.state.ms;
    l->buttons = in->buttons;
    l->sent = app.sent_buttons;
    l->stick[0] = in->lx;
    l->stick[1] = in->ly;
    l->stick[2] = in->rx;
    l->stick[3] = in->ry;
    for (uint32_t i = 0; i < 3U; i++) {
        l->accel[i] = m->accel[i];
        l->gyro[i] = m->gyro[i];
        l->gyro_zero[i] = app.imu.bias[i];
    }
    l->battery_mv = (uint16_t)app.battery.mv;
    l->battery_percent = app.state.battery_percent;
    l->asserts = (uint8_t)(assert_count > 255U ? 255U : assert_count);
    l->profile = app.profile;
}

/* Live values cost time and power, so they are only collected while a host keeps asking. */
static void run_live(uint32_t now) {
    pad_effects_t *e = &app.config.effects;
    if (e->live_wanted) {
        e->live_wanted = false;
        if (!app.live || now - app.live_ms >= LIVE_KEEP_MS) {
            app.live_ms = now;
            app.config.live.longest_ms = 0;
        }
        if (!app.live) {
            app.live = true;
            app.live_temp_ms = now - LIVE_TEMP_MS;
        }
    }
    if (!app.live) return;
    if (since(now, app.live_ms) >= LIVE_MS) {
        app.live = false;
        app.config.live = (live_t){0};
        return;
    }
    if (since(now, app.live_temp_ms) >= LIVE_TEMP_MS) {
        app.live_temp_ms = now;
        app.config.live.chip_temp = adc_read(ADC_CHIP_TEMP);
        app.config.live.sensor_temp = imu_temperature(&app.imu);
    }
    set_live();
}

static void run_lights(uint32_t now) {
    static const uint8_t mode_lights[MODE_COUNT] = {1, 2, 4, 8, 2 | 4}; /* Elite: Xbox's and the next */
    const pad_effects_t *e = &app.config.effects;
    lights_t l = {.charging = app.usb_power && !board_charged(),
                  .battery_low = battery_low(&app.battery)};
    l.player = e->lights_set ? e->player_lights : mode_lights[app.config.mode];
    if (since(now, app.show_ms) >= SHOW_MS) app.show = 0;
    if (app.show != 0U) l.player = (now / SHOW_BLINK_MS) % 2U == 0U ? app.show : 0U;
    if (link_active()) l.link = LIGHT_ON;
    else if (app.bt_on) l.link = bt_state() == BT_VISIBLE ? LIGHT_FAST : LIGHT_SLOW;
    if (app.sticks.calibrating) l.link = LIGHT_SLOW;
    if (app.extras.in_use) l.function = LIGHT_FAST;
    lights_show(&l, now);
}

static void run_calibration(uint32_t now) {
    const uint32_t b = app.state.in.buttons;
    if (!app.sticks.calibrating) {
        if (!hold_due(&app.calibrate, b, CALIBRATE_BUTTONS, CALIBRATE_HOLD_MS, now)) return;
        sticks_calibrate(&app.sticks);
        app.calibrate_ms = now;
        app.calibrate_released = false;
        return;
    }
    if ((b & CALIBRATE_BUTTONS) == 0U) app.calibrate_released = true;
    if (since(now, app.calibrate_ms) > CALIBRATE_LIMIT_MS) {
        load_sticks();
        return;
    }
    if (!hold_due(&app.calibrate_save, b, CALIBRATE_BUTTONS, CALIBRATE_SAVE_MS, now) || !app.calibrate_released) return;
    if (!sticks_finish(&app.sticks)) {
        load_sticks(); /* not moved all around: keep the old one */
        return;
    }
    for (uint32_t i = 0; i < STICK_AXES * 3U; i++) app.saved.stick_cal[i / 3U][i % 3U] = app.sticks.cal[i / 3U][i % 3U];
    app.saved.stick_cal_valid = true;
    save_soon();
}

static uint32_t idle_limit(uint32_t now) {
    const bool active = link_active();
    if (app.linked && !active) {
        app.lost = true;
        app.lost_ms = now;
        app.used_ms = now;
    }
    if (active || app.used_ms != app.lost_ms) app.lost = false;
    app.linked = active;
    if (active) return IDLE_CONNECTED_MS;
    return app.lost ? IDLE_LOST_MS : IDLE_ALONE_MS;
}

/* The other wireless link needs a fresh start. On battery that switches the pad off. */
static void run_switch(uint32_t now) {
    if (radio_link() == app.wireless || usb_link_mounted()) app.wireless_ms = now;
    if (since(now, app.wireless_ms) < SWITCH_MS) return;
    if (app.save_due) app.save_due = !store_save(&app.saved);
    stop_links();
    soc_reset();
}

static void run_power(uint32_t now) {
    const uint32_t b = app.state.in.buttons;
    if (link_active() || usb_link_mounted()) app.met_ms = now;
    /* cppcheck-suppress knownConditionTrueFalse ; true only in the trial image */
    if (trial_over(now)) enter_bootloader();
    /* Until then unplugging ends any hang. On battery the user would have to hold Home that long, so there it is at once. */
    if (!app.held && (!app.usb_power || since(now, app.start_ms) >= POWER_HOLD_MS)) {
        app.held = true;
        board_power_hold();
    }
    app.home_free = app.home_free || (board_buttons() & PAD_BIT(PAD_HOME)) == 0U;
    if (app.home_free && hold_due(&app.off, b, PAD_BIT(PAD_HOME), OFF_HOLD_MS, now)) switch_off(STOP_HOME);
    if (battery_empty(&app.battery)) switch_off(STOP_BATTERY);
    if (!usb_link_mounted() && since(now, app.used_ms) > idle_limit(now)) switch_off(STOP_IDLE);
    if (hold_due(&app.pair, b, PAD_BIT(PAD_PAIR), PAIR_HOLD_MS, now) && !usb_link_mounted()) {
        start_radio();
        start_bluetooth(true); /* the known host stays stored until a new one has paired */
        start_usb();
    }
    if (app.save_due && since(now, app.save_ms) >= SAVE_DELAY_MS) {
        app.save_due = false;
        app.save_failed = !P10_ASSERT(store_save(&app.saved)); /* the pad works on without saving */
    }
}

void app_tick(uint32_t now_ms) {
    const uint32_t passed = since(now_ms, app.tick_ms);
    app.tick_ms = now_ms;
    if (passed > app.config.live.longest_ms) app.config.live.longest_ms = (uint8_t)(passed > 255U ? 255U : passed);
    read_inputs(now_ms);
    read_battery(now_ms);
    run_links(now_ms);
    run_effects(now_ms);
    run_changes(now_ms);
    run_live(now_ms);
    run_lights(now_ms);
    run_calibration(now_ms);
    run_switch(now_ms);
    run_power(now_ms);
}
