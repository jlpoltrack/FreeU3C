#include "console_menu.h"

#include "board.h"
#include "holds.h"
#include "p10.h"
#include "pad_input.h"
#include "pins.h"
#include "radio_core.h"
#include "recovery.h"
#include "soc.h"
#include "usb_console.h"

#define RADIO_TRIES 3U
#define HOME_MS 1000U
#define OPEN_MS 300U /* a terminal may drop what comes sooner */
#define ALONE_MS 60000U

volatile uint32_t assert_count;
volatile int assert_line;

void p10_assert_failed(const char *file, int line) {
    (void)file;
    assert_count++;
    assert_line = line;
}

static bool radio_ok;

bool console_radio_ok(void) {
    return radio_ok;
}

void console_line(const char *name, uint32_t value) {
    console_text(name);
    console_number(value);
    console_text("\n");
}

void console_restart(void) {
    console_text("restarts now\n");
    console_flush();
    soc_reset();
}

void console_boot(void) {
    console_text("to boot mode\n");
    console_flush();
    recovery_enter(false);
}

static void run(const console_step_t *s) {
    console_text("\nabout to: ");
    console_text(s->what);
    console_text("\n");
    console_flush();
    board_led(LED_FUNCTION, true);
    const uint32_t start = soc_millis();
    s->run();
    const uint32_t took = soc_millis() - start;
    board_led(LED_FUNCTION, false);
    console_line("done, ms: ", took);
    console_flush();
}

static void help(void) {
    console_text("\nkeys:\n");
    for (uint32_t i = 0; i < console_step_count; i++) {
        const char key[2] = {console_steps[i].key, '\0'};
        console_text(key);
        console_text("  ");
        console_text(console_steps[i].what);
        console_text("\n");
    }
    console_text("x  all of");
    for (uint32_t i = 0; i < console_step_count; i++) {
        const char key[3] = {' ', console_steps[i].key, '\0'};
        if (console_steps[i].in_all) console_text(key);
    }
    console_text("\n");
}

static void on_key(char key) {
    bool known = key == '\r' || key == '\n';
    for (uint32_t i = 0; i < console_step_count; i++) {
        if (key != console_steps[i].key && !(key == 'x' && console_steps[i].in_all)) continue;
        known = true;
        run(&console_steps[i]);
    }
    if (!known) help();
    console_text("> ");
    console_flush();
}

/* Lamps: battery = started, 1 = radio, 2 = USB on, 4 = the computer has set it up, Status = port open, Mapping = a step runs. */
int main(void) {
    const uint32_t held = recovery_start(false);
    (void)held;
    board_led(LED_BATTERY, true);
    console_text("\n--- start ---\n");
    for (uint32_t i = 0; i < RADIO_TRIES && !radio_ok; i++) {
        soc_watchdog_kick();
        radio_ok = radio_start();
    }
    soc_watchdog_kick();
    board_led(LED_PLAYER1, radio_ok);
    if (radio_ok) board_led(LED_PLAYER2, console_start());
    hold_t home = {0};
    bool open = false;
    bool seen = false;
    for (;;) {
        console_poll();
        const uint32_t now = soc_millis();
        seen = seen || console_ready();
        if (!seen && now >= ALONE_MS) recovery_enter(false); /* no computer: boot mode is more use than this */
        board_led(LED_PLAYER4, console_ready());
        board_led(LED_LINK, console_open());
        if (console_open() && !open) {
            console_wait(OPEN_MS);
            console_show_log();
            on_key('?');
        }
        open = console_open();
        if (hold_due(&home, board_buttons(), PAD_BIT(PAD_HOME), HOME_MS, now)) recovery_enter(true);
        const char key = console_key();
        if (key != '\0') on_key(key);
    }
}
