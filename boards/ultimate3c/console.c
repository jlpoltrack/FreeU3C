/* Test image: a USB serial port, and one step of the start per key. It reads only: no flash or one-time memory is ever written.
 * USB power only, as it never holds the power. Steps: docs/second-session.md, part E. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "adc.h"
#include "board.h"
#include "console_bt.h"
#include "console_ep0.h"
#include "console_menu.h"
#include "console_probe.h"
#include "console_sensor.h"
#include "flash.h"
#include "holds.h"
#include "i2c.h"
#include "identity.h"
#include "imu.h"
#include "p10.h"
#include "pad_input.h"
#include "pins.h"
#include "radio_core.h"
#include "radio_ring.h"
#include "radio_source.h"
#include "recovery.h"
#include "rom.h"
#include "soc_yc3121.h"
#include "usb_console.h"
#include "yc3121.h"

#define SENSOR_MS 3000U
#define SENSOR_WAKE_MS 60U
#define SENSOR_DEVICE 0x68U
#define SENSOR_END 0x80U
#define SENSOR_ROW 16U
#define SENSOR_SAMPLES 10U
#define SENSOR_GAP_MS 100U
#define EVENT_MAX 4U /* only type, code and length: the data can hold a host's address */
#define BUTTONS_MS 30000U
#define LAMP_MS 1500U

static void hex_line(const char *name, uint32_t value) {
    console_text(name);
    console_hex(value, 8);
    console_text("\n");
}

static void show_ring(const char *name, uint32_t block) {
    const volatile uint8_t *p = &radio_window()[block];
    uint32_t at[4];
    for (uint32_t i = 0; i < 4U; i++) at[i] = p[2U * i] | ((uint32_t)p[2U * i + 1U] << 8);
    console_text(name);
    for (uint32_t i = 0; i < 4U; i++) {
        console_text(" ");
        console_hex(at[i], 4);
    }
    if (at[2] == at[3]) {
        console_text(" empty\n");
        return;
    }
    console_text(" holds");
    for (uint32_t i = 0; i < EVENT_MAX && at[2] + i < at[3] && at[3] < RADIO_RING_RX; i++) {
        console_text(" ");
        console_hex(radio_window()[at[2] + i], 2);
    }
    console_text("\n");
}

static void step_info(void) {
    hex_line("reset cause at start: ", soc_reset_cause(false));
    hex_line("reset cause now:      ", soc_reset_cause(true));
    hex_line("HCLK_CON: ", SYSCTRL_HCLK_CON);
    hex_line("CLK_CLS:  ", SYSCTRL_CLK_CLS);
    hex_line("WDT:      ", WDT_CONFIG);
    hex_line("QSPI:     ", QSPI_CTRL);
    console_line("asserts: ", assert_count);
    console_line("radio started: ", console_radio_ok() ? 1U : 0U);
    console_line("radio answered after ms: ", radio_ready_ms());
    hex_line("microcode at: ", (uint32_t)radio_source());
    console_text("rings: start end read write\n");
    show_ring("from radio", RADIO_RING_RX);
    show_ring("to radio  ", RADIO_RING_TX);
}

static uint32_t not_blank(const uint8_t *data, uint32_t len) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < len; i++) n += data[i] != 0xFFU ? 1U : 0U;
    return n;
}

/* The place for our settings: is it free? */
static void step_flash(void) {
    static uint8_t page[FLASH_PAGE_SIZE];
    uint32_t failed = 0;
    uint32_t used = 0;
    for (uint32_t at = FLASH_STORE_A; at < FLASH_STORE_B + FLASH_SECTOR_SIZE; at += FLASH_PAGE_SIZE) {
        if (flash_read_page(at, page)) used += not_blank(page, sizeof(page));
        else failed++;
        console_poll();
    }
    console_line("pages that failed: ", failed);
    console_line("bytes not FF in 8192: ", used);
}

/* Never prints the unit's number. */
static void step_id(void) {
    uint8_t number[6] = {0};
    uint32_t zeros = 0;
    rom_otp_on();
    rom_otp_read(2, number, sizeof(number)); /* as in identity.c */
    rom_otp_off();
    for (uint32_t i = 0; i < sizeof(number); i++) zeros += number[i] == 0U ? 1U : 0U;
    console_line("the chip's own bytes, not FF of 6: ", not_blank(number, sizeof(number)));
    console_line("of these zero: ", zeros);
    identity_address(MODE_GENERIC, 0, number);
    console_text("address formed\n");
}

static void step_calibration(void) {
    uint16_t cal[STICK_AXES][3] = {{0}};
    if (!identity_stick_cal(cal)) {
        console_text("no valid stock calibration\n");
        return;
    }
    for (uint32_t i = 0; i < STICK_AXES; i++) {
        for (uint32_t k = 0; k < 3U; k++) {
            console_number(cal[i][k]);
            console_text(k == 2U ? "\n" : " ");
        }
    }
}

static void step_adc(void) {
    static const char *const name[ADC_COUNT] = {"left X ", "left Y ", "right X ", "right Y ", "battery ", "chip temperature "};
    adc_init();
    for (uint32_t i = 0; i < (uint32_t)ADC_COUNT; i++) console_line(name[i], adc_read((adc_input_t)i));
    console_line("battery mV ", adc_battery_mv(adc_read(ADC_BATTERY)));
}

/* The registers of the sensor at 0x68: what our data and set-up addresses hold before and after the set-up. */
static void show_sensor(const char *when) {
    uint8_t d[SENSOR_ROW];
    console_text(when);
    console_text("\n");
    for (uint32_t at = 0; at < SENSOR_END; at += SENSOR_ROW) {
        const bool ok = i2c_read(SENSOR_DEVICE, (uint8_t)at, d, sizeof(d));
        console_hex(at, 2);
        console_text(ok ? ":" : ": no answer");
        for (uint32_t i = 0; ok && i < SENSOR_ROW; i++) {
            console_text(" ");
            console_hex(d[i], 2);
        }
        console_text("\n");
    }
}

static void step_sensor(void) {
    imu_t imu = {0};
    imu_init(&imu, soc_millis());
    console_wait(SENSOR_WAKE_MS);
    show_sensor("registers before the set-up");
    for (uint32_t i = 0; i < SENSOR_MS && imu.state != IMU_READY; i++) {
        imu_task(&imu, soc_millis());
        console_wait(1);
    }
    console_line("state (2 = ready): ", (uint32_t)imu.state);
    console_line("type (4 = ID 86): ", imu.type);
    if (imu.state != IMU_READY) return;
    show_sensor("registers after it");
    console_text("accel, gyro: all 0 = no sample\n");
    for (uint32_t n = 0; n < SENSOR_SAMPLES; n++) {
        motion_t motion = {0};
        imu_read(&imu, &motion);
        for (uint32_t i = 0; i < 6U; i++) {
            console_hex((uint16_t)(i < 3U ? motion.accel[i] : motion.gyro[i - 3U]), 4);
            console_text(i == 5U ? "\n" : " ");
        }
        console_wait(SENSOR_GAP_MS);
    }
}

static void step_buttons(void) {
    static const char *const name[PAD_BUTTONS] = {"A", "B", "X", "Y", "L", "R", "ZL", "ZR", "MINUS", "PLUS", "L3", "R3", "HOME",
                                                  "CAPTURE", "L4", "R4", "PL", "PR", "UP", "DOWN", "LEFT", "RIGHT", "STAR", "PAIR"};
    uint32_t before = board_buttons();
    console_text("press every button once, within 30 s; now held: ");
    hex_line("", before);
    const uint32_t start = soc_millis();
    while (soc_millis() - start < BUTTONS_MS) {
        const uint32_t now = board_buttons();
        for (uint32_t b = 0; b < (uint32_t)PAD_BUTTONS; b++) {
            if ((now & ~before & PAD_BIT(b)) == 0U) continue;
            console_text(name[b]);
            console_text(" ");
        }
        before = now;
        const char dropped = console_key(); /* nothing typed meanwhile runs later */
        (void)dropped;
        console_flush(); /* also the pause that ignores bouncing */
    }
    console_text("\n");
}

static void step_lamps(void) {
    static const char *const name[LED_COUNT] = {"player 1", "player 2", "player 3 (stays dark: debugger pin)", "player 4", "Status", "Mapping", "battery"};
    for (uint32_t i = 0; i < (uint32_t)LED_COUNT; i++) board_led((led_t)i, false);
    for (uint32_t i = 0; i < (uint32_t)LED_COUNT; i++) {
        console_text(name[i]);
        console_text("\n");
        console_flush();
        board_led((led_t)i, true);
        console_wait(LAMP_MS);
        board_led((led_t)i, false);
    }
}

/* The Mac's log has its own times, which show how fast our clock really runs. */
static void step_clock(void) {
    console_text("10 s by our clock, from here\n");
    console_flush();
    const uint32_t start = soc_millis();
    while (soc_millis() - start < 10000U) console_poll();
    console_text("to here\n1000 passes of soc_delay_ms(1) took ms: ");
    console_flush();
    const uint32_t loop = soc_millis();
    for (uint32_t i = 0; i < 1000U; i++) soc_delay_ms(1);
    console_number(soc_millis() - loop);
    console_text("\n");
}

static void step_hang(void) {
    console_text("hangs now; the watchdog should restart the pad into boot mode\n");
    console_flush();
    for (;;) { /* on purpose without the watchdog kick */
    }
}

static void step_fault(void) {
    console_text("faults now; the pad should end in boot mode, as after a hang\n");
    console_flush();
    __asm__ volatile(".inst.n 0xDE00"); /* an instruction that no processor has */
}

const console_step_t console_steps[] = {
    {'i', true, "reset cause, clocks, radio rings", step_info},
    {'f', true, "read the flash for our settings", step_flash},
    {'o', true, "read the chip's number (not shown)", step_id},
    {'c', true, "read stock's stick calibration", step_calibration},
    {'a', true, "sticks and battery", step_adc},
    {'m', true, "motion sensor", step_sensor},
    {'y', false, "motion sensor: many starts, about 1 min", sensor_rounds},
    {'b', false, "buttons, 30 s", step_buttons},
    {'l', false, "lamps, one by one", step_lamps},
    {'t', false, "clock test, 11 s", step_clock},
    {'p', false, "battery and charger, 13 s", probe_battery},
    {'r', false, "Bluetooth set-up, once per start", bt_step_setup},
    {'v', false, "the same, then visible for 60 s", bt_step_visible},
    {'w', false, "Bluetooth: pair and play, at most 5 min", bt_step_pair},
    {'u', false, "USB test: counts and trace since the last u", ep0_show},
    {'n', false, "USB test: late interrupt, 0 40 60 100 us", ep0_late},
    {'s', false, "USB test: how to refuse a request, 4 ways", ep0_refuse},
    {'q', false, "USB test: trace on or off", ep0_trace},
    {'e', false, "USB test: input reports on or off", ep0_stream},
    {'g', false, "restart", console_restart},
    {'h', false, "hang: tests the watchdog", step_hang},
    {'k', false, "crash: tests the fault handler", step_fault},
    {'j', false, "jump to boot mode", console_boot},
};
const uint32_t console_step_count = sizeof(console_steps) / sizeof(console_steps[0]);
