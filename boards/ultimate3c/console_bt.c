#include "console_bt.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "adc.h"
#include "board.h"
#include "bt.h"
#include "identity.h"
#include "mode.h"
#include "p10.h"
#include "pins.h"
#include "radio_core.h"
#include "radio_ring.h"
#include "soc.h"
#include "usb_console.h"

#define SETUP_MS 5000U
#define VISIBLE_MS 60000U
#define PAIR_MS 300000U
#define COUNT_MS 10000U
#define PACKETS 8U /* looked at per pass, in each direction */
#define SHORT 4U
#define CMD_REPORT 0xB0U
#define CMD_CONTROL 0xB2U
#define STICK_CENTRE 2280 /* about, on the owner's pad */
#define STICK_SCALE 30

/* One direction of the radio's rings, read along with bt_link.c. */
typedef struct {
    const char *name;
    uint16_t block;
    uint32_t seen;
} watch_t;

typedef struct {
    uint8_t code;
    const char *what;
} event_name_t;

static struct {
    watch_t events, commands;
    uint32_t start_ms, reports, counted_ms, buttons;
} log_state;

static uint32_t pointer(uint32_t block, uint32_t which) {
    const volatile uint8_t *w = radio_window();
    return w[block + which] | ((uint32_t)w[block + which + 1U] << 8);
}

static void line_start(void) {
    console_text("ms ");
    console_number(soc_millis() - log_state.start_ms);
    console_text(" ");
}

static const char *event_name(uint8_t code) {
    static const event_name_t names[] = {
        {0x00, "link up?"}, {0x03, "link down"}, {0x06, "done"}, {0x0E, "asks to confirm the pairing"}, {0xB0, "HID connected"},
        {0xB1, "call failed"}, {0xB2, "output from the host"}, {0xB5, "new pairing"}, {0xB6, "HID disconnected"},
        {0xB8, "sniff interval"}, {0xB9, "link up, no HID yet"}, {0xBC, "control"}, {0xBF, "control"}};
    for (uint32_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (names[i].code == code) return names[i].what;
    }
    return "?";
}

/* Only short data in full, as an address has 6 bytes and a key 16. Of HID messages the type and the report's ID. */
static uint32_t shown(bool event, uint8_t code, uint32_t len) {
    const bool hid = event ? (code == 0xB2U || code == 0xBCU || code == 0xBFU) : code == CMD_CONTROL;
    if (hid) return len < 2U ? len : 2U;
    return len <= SHORT ? len : 0U;
}

static void show_packet(const watch_t *r, bool event, const uint8_t *d, uint32_t len) {
    if (!P10_ASSERT(r != NULL && d != NULL)) return;
    line_start();
    console_text(r->name);
    console_text(" ");
    console_hex(d[1], 2);
    if (event) {
        console_text(" ");
        console_text(event_name(d[1]));
    }
    console_text(", bytes ");
    console_number(len);
    const uint32_t n = shown(event, d[1], len);
    if (n > 0U) console_text(":");
    for (uint32_t i = 0; i < n; i++) {
        console_text(" ");
        console_hex(d[RADIO_HEADER_SIZE + i], 2);
    }
    console_text("\n");
}

/* Prints what was put in a ring since the last call. The bytes stay there after they were taken. */
static void follow(watch_t *r, bool event) {
    const volatile uint8_t *w = radio_window();
    for (uint32_t packet = 0; packet < PACKETS; packet++) {
        const uint32_t start = pointer(r->block, 0);
        const uint32_t end = pointer(r->block, 2);
        const uint32_t stop = pointer(r->block, 6);
        const uint32_t at = r->seen;
        if (at == stop || start >= end || end >= RADIO_RING_RX || at < start || at > end) return;
        const uint32_t size = end - start + 1U;
        uint8_t d[RADIO_HEADER_SIZE + SHORT];
        for (uint32_t i = 0; i < sizeof(d); i++) d[i] = w[start + (at - start + i) % size];
        const uint32_t len = d[2] | ((uint32_t)d[3] << 8);
        r->seen = start + (at - start + RADIO_HEADER_SIZE + len) % size;
        if (!event && d[1] == CMD_REPORT) log_state.reports++;
        else show_packet(r, event, d, len);
    }
}

static int16_t stick(adc_input_t input) {
    const int32_t v = ((int32_t)adc_read(input) - STICK_CENTRE) * STICK_SCALE;
    if (v > 32767) return 32767;
    return (int16_t)(v < -32767 ? -32767 : v);
}

static void read_pad(pad_state_t *s) {
    s->in.buttons = board_buttons();
    s->in.lx = stick(ADC_LEFT_X);
    s->in.ly = stick(ADC_LEFT_Y);
    s->in.rx = stick(ADC_RIGHT_X);
    s->in.ry = stick(ADC_RIGHT_Y);
    if (s->in.buttons == log_state.buttons) return;
    log_state.buttons = s->in.buttons;
    line_start();
    console_text("buttons ");
    console_hex(s->in.buttons, 6);
    console_text("\n");
}

static void show_state(bt_state_t state) {
    static const char *const name[] = {"set-up", "visible", "calls the host", "connected", "failed"};
    line_start();
    console_text("state: ");
    console_text((uint32_t)state < sizeof(name) / sizeof(name[0]) ? name[state] : "?");
    console_text("\n");
    board_led(LED_LINK, state == BT_CONNECTED);
}

static void show_reports(uint32_t now) {
    if (now - log_state.counted_ms < COUNT_MS) return;
    log_state.counted_ms = now;
    if (log_state.reports == 0U) return;
    line_start();
    console_text("reports sent in 10 s: ");
    console_number(log_state.reports);
    console_text("\n");
    log_state.reports = 0;
}

/* Runs the firmware's Bluetooth code for at most ms, until it leaves the set-up, or until a key comes. */
static void run_bluetooth(mode_config_t *c, uint32_t ms, bool only_setup) {
    static pad_state_t pad;
    const uint32_t start = soc_millis();
    uint32_t last = start;
    bt_state_t state = bt_state();
    while (soc_millis() - start < ms && !(only_setup && bt_state() != BT_SETUP) && console_key() == '\0') {
        console_poll();
        const uint32_t now = soc_millis();
        if (now == last) continue;
        last = now;
        pad.ms = now;
        if (!only_setup) read_pad(&pad);
        follow(&log_state.events, true);
        bt_task(c, &pad);
        follow(&log_state.commands, false);
        show_reports(now);
        if (bt_state() == state) continue;
        state = bt_state();
        show_state(state);
    }
}

static void bluetooth(uint32_t visible_ms) {
    static mode_config_t c;
    static bool used;
    if (used) {
        console_text("only once per start: press g first\n");
        return;
    }
    used = true;
    log_state.events = (watch_t){"<", RADIO_RING_RX, pointer(RADIO_RING_RX, 4)};
    log_state.commands = (watch_t){">", RADIO_RING_TX, pointer(RADIO_RING_TX, 6)};
    log_state.start_ms = log_state.counted_ms = soc_millis();
    log_state.buttons = 0;
    c = (mode_config_t){.mode = MODE_GENERIC, .link = LINK_BT, .settings = settings_default()};
    identity_address(MODE_GENERIC, 0, c.address);
    if (!bt_start(&c, NULL, soc_millis())) {
        console_text("bt_start failed\n");
        return;
    }
    run_bluetooth(&c, SETUP_MS, true);
    if (visible_ms > 0U && bt_state() == BT_VISIBLE) run_bluetooth(&c, visible_ms, false);
    console_text("at the end ");
    show_state(bt_state());
    bt_stop();
    board_led(LED_LINK, false);
}

void bt_step_setup(void) {
    bluetooth(0);
}

void bt_step_visible(void) {
    bluetooth(VISIBLE_MS);
}

void bt_step_pair(void) {
    console_text("pair the pad now, then press buttons and move the sticks; any key ends it\n");
    bluetooth(PAIR_MS);
}
