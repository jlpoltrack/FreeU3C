/* The 2.4 GHz adapter's firmware: takes the pad's state from the air and acts as the pad over USB, in the pad's mode. */
#include <stddef.h>

#include "adc.h"
#include "air_dongle.h"
#include "ble_radio.h"
#include "dongle_board.h"
#include "dongle_store.h"
#include "identity.h"
#include "mode.h"
#include "p10.h"
#include "soc_ch585.h"
#include "usb_link.h"

#define HOLD_MS 150U      /* without news from the pad, its last state stands this long; then everything is let go */
#define GONE_MS 3000U     /* and after this the computer sees that the pad is off */
#define USB_OFF_MS 300U   /* between two kinds of device, for the computer to notice */
#define USB_LIMIT_MS 60000U /* a computer that never manages to set us up: the bootloader is all that can help */
#define RADIO_WAIT_MS 2000U /* USB comes first, so that a fault in the radio cannot hide it */
#define PAIR_MS 60000U    /* a new pad may pair for this long after plugging in, or until the first has */
#define CALIBRATE_MS 120000U
#define RADIO_TRIES 3U

volatile uint32_t assert_count;
volatile int assert_line;

static struct {
    mode_config_t config;
    pad_state_t state; /* last sent to the computer */
    uint32_t buttons;  /* at the last tick */
    bool usb_on, was_mounted;
    uint32_t usb_off_ms;
    uint32_t pad_ms; /* last time the pad was there */
    bool radio_on, open;
    bool paired, paired_now; /* ever, and since it was plugged in */
    uint32_t calibrated_ms;
} g;

void p10_assert_failed(const char *file, int line) {
    (void)file;
    assert_count++;
    assert_line = line;
}

static void __attribute__((noreturn)) enter_bootloader(void) {
    if (g.radio_on) air_dongle_stop();
    usb_link_stop();
    soc_enter_bootloader();
}

/* Never the same twice, also between two adapters that got the same noise. */
static uint32_t new_id(void) {
    uint8_t a[6];
    identity_address(MODE_GENERIC, 0, a);
    return air_id_from(ble_radio_random() ^ ((uint32_t)a[3] << 16 | (uint32_t)a[4] << 8 | a[5]));
}

static void start_radio(uint32_t now) {
    uint32_t id = 0;
    g.radio_on = true;
    g.calibrated_ms = now;
    adc_init(); /* its noise makes the random numbers */
    g.paired = dongle_store_load(&id) && air_id_good(id);
    if (!ble_radio_start(g.config.address) || !packet_start(air_dongle_event)) enter_bootloader();
    air_dongle_start(g.paired ? id : 0U);
}

static void run_pairing(uint32_t now) {
    uint32_t id = 0;
    if (air_dongle_take_id(&id)) {
        g.paired = true;
        g.paired_now = true;
        g.open = false;
        air_dongle_open(false, 0);
        (void)P10_ASSERT(dongle_store_save(id)); /* works until it is unplugged */
    }
    const bool open = !g.paired || (now < PAIR_MS && !g.paired_now);
    if (open == g.open) return;
    g.open = open;
    air_dongle_open(open, open ? new_id() : 0U);
}

/* Shows the computer a pad in the right mode, or none. */
static void run_usb(uint32_t now, bool pad, pad_mode_t mode) {
    if (pad) g.pad_ms = now;
    const bool idle = !pad && (g.config.idle || now - g.pad_ms >= GONE_MS);
    const pad_mode_t wanted = pad ? mode : g.config.mode;
    if (g.usb_on && (idle != g.config.idle || wanted != g.config.mode)) {
        usb_link_stop();
        g.usb_on = false;
        g.usb_off_ms = now;
    }
    if (!g.usb_on && now - g.usb_off_ms >= USB_OFF_MS) {
        g.config.idle = idle;
        g.config.mode = wanted;
        g.usb_on = usb_link_start(&g.config);
    }
    if (g.usb_on) usb_link_task(&g.state);
    g.was_mounted = g.was_mounted || usb_link_mounted();
    if (!g.was_mounted && now >= USB_LIMIT_MS && usb_dcd_was_reset()) enter_bootloader();
    if (g.config.effects.enter_bootloader) enter_bootloader();
}

static void post_status(bool pad_shown) {
    const pad_effects_t *e = &g.config.effects;
    const air_status_t status = {.awake = pad_shown && usb_link_active(),
                                 .lights_set = e->lights_set,
                                 .player_lights = e->player_lights,
                                 .outputs = (uint8_t)e->outputs,
                                 .rumble_strong = e->rumble_strong,
                                 .rumble_weak = e->rumble_weak,
                                 .rumble_ms = (uint16_t)(e->rumble_ms > 0xFFFFU ? 0xFFFFU : e->rumble_ms)};
    air_dongle_post(&status);
}

static void run_radio(uint32_t now) {
    air_dongle_watch();
    run_pairing(now);
    if (now - g.calibrated_ms < CALIBRATE_MS) return;
    g.calibrated_ms = now;
    air_dongle_pause(true); /* costs a few packets */
    packet_calibrate();
    air_dongle_pause(false);
}

static void tick(uint32_t now) {
    air_input_t in = {.mode = g.config.mode};
    if (!g.radio_on && (g.was_mounted || now >= RADIO_WAIT_MS)) start_radio(now);
    if (g.radio_on) run_radio(now);
    const bool pad = g.radio_on && air_dongle_input(&in, HOLD_MS);
    if (pad) g.state = in.state;
    else g.state.in = (pad_input_t){0};
    g.state.ms = now;
    if ((g.state.in.buttons & ~g.buttons) != 0U) usb_link_wake_host();
    g.buttons = g.state.in.buttons;
    run_usb(now, pad, in.mode);
    if (g.radio_on) post_status(g.usb_on && !g.config.idle);
    dongle_light(pad || (g.radio_on && now / (g.open ? 125U : 1000U) % 2U == 0U));
}

int main(void) {
    const bool hung = dongle_board_start(false);
    (void)hung; /* always false: after a hang it does not return */
    uint32_t last = soc_millis();
    g.config.adapter = true;
    g.config.idle = true;
    g.config.settings = settings_default();
    g.usb_off_ms = last - USB_OFF_MS;
    identity_address(MODE_GENERIC, 0, g.config.address);
    for (;;) {
        const uint32_t now = soc_millis();
        if (now != last) {
            last = now;
            soc_watchdog_kick();
            tick(now);
        }
        soc_sleep(last);
    }
}
