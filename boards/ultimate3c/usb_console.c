#include "usb_console.h"

#include <stddef.h>

#include "bytes.h"
#include "console_ep0.h"
#include "p10.h"
#include "soc.h"
#include "tusb.h"
#include "usb_link.h"

#define EP_NOTICE 0x83U
#define EP_OUT 0x02U
#define EP_IN 0x81U
#define EP_TEST 0x82U
#define CONFIG_SIZE (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + TUD_HID_DESC_LEN)
#define LOG_SIZE 2048U
#define WAIT_MS 500U
#define GONE_MS 20U /* for the last packet, which has left the buffer but maybe not the chip */
#define TEXT_MAX 200U

static struct {
    uint32_t end; /* counts on */
    char text[LOG_SIZE];
} kept;

const uint8_t *tud_descriptor_device_cb(void) {
    static const tusb_desc_device_t device = {
        .bLength = sizeof(tusb_desc_device_t), .bDescriptorType = TUSB_DESC_DEVICE, .bcdUSB = 0x0200,
        .bDeviceClass = TUSB_CLASS_MISC, .bDeviceSubClass = MISC_SUBCLASS_COMMON, .bDeviceProtocol = MISC_PROTOCOL_IAD,
        .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE, .idVendor = 0x1209, .idProduct = 0x0002, .bcdDevice = 0x0102,
        .iManufacturer = 1, .iProduct = 2, .bNumConfigurations = 1};
    return (const uint8_t *)&device;
}

const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    static const uint8_t descriptor[CONFIG_SIZE] = {TUD_CONFIG_DESCRIPTOR(1, 3, 0, CONFIG_SIZE, 0, 500),
                                                    TUD_CDC_DESCRIPTOR(0, 0, EP_NOTICE, 8, EP_OUT, EP_IN, 64),
                                                    TUD_HID_DESCRIPTOR(2, 0, HID_ITF_PROTOCOL_NONE, CONSOLE_REPORT_SIZE, EP_TEST, 32, 1)};
    (void)index;
    return descriptor;
}

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    static uint16_t out[24];
    static const char *const text[] = {"", "Open firmware", "Ultimate 3C console"};
    (void)langid;
    if (index >= sizeof(text) / sizeof(text[0])) return NULL;
    uint32_t len = 0;
    for (; text[index][len] != '\0' && len < 23U; len++) out[1U + len] = (uint8_t)text[index][len];
    if (index == 0U) {
        out[1] = 0x0409; /* English (US) */
        len = 1;
    }
    out[0] = (uint16_t)(((uint32_t)TUSB_DESC_STRING << 8) | (2U * len + 2U));
    return out;
}

uint32_t tusb_time_millis_api(void) {
    return soc_millis();
}

bool console_start(void) {
    const tusb_rhport_init_t init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL};
    return tusb_rhport_init(0, &init);
}

void console_poll(void) {
    soc_watchdog_kick();
    if (!tud_inited()) return;
    usb_dcd_poll();
    tud_task();
    ep0_poll();
}

void console_wait(uint32_t ms) {
    const uint32_t start = soc_millis();
    if (tud_inited()) (void)tud_cdc_write_flush(); /* a part of a packet would wait for the rest */
    for (uint32_t i = 0; i < ms && soc_millis() - start < ms; i++) { /* a pass takes longer than its 1 ms */
        console_poll();
        soc_delay_ms(1);
    }
}

bool console_ready(void) {
    return tud_inited() && tud_mounted();
}

bool console_open(void) {
    return console_ready() && tud_cdc_connected();
}

char console_key(void) {
    if (!console_open() || tud_cdc_available() == 0U) return '\0';
    const int32_t key = tud_cdc_read_char();
    return key > 0 && key < 128 ? (char)key : '\0';
}

/* Gives up at once if nobody has the port open, and otherwise after WAIT_MS. */
static void send(char c) {
    for (uint32_t i = 0; i < WAIT_MS && console_open(); i++) {
        if (tud_cdc_write_available() != 0U) {
            (void)tud_cdc_write_char(c);
            return;
        }
        (void)tud_cdc_write_flush();
        console_wait(1);
    }
}

static void put(char c) {
    kept.text[kept.end % LOG_SIZE] = c;
    kept.end++;
    send(c);
}

void console_text(const char *text) {
    if (!P10_ASSERT(text != NULL)) return;
    for (uint32_t i = 0; i < TEXT_MAX && text[i] != '\0'; i++) {
        if (text[i] == '\n') put('\r');
        put(text[i]);
    }
}

void console_number(uint32_t value) {
    char digits[10];
    uint32_t n = 0;
    uint32_t left = value;
    do {
        digits[n++] = (char)('0' + (char)(left % 10U));
        left /= 10U;
    } while (left != 0U && n < sizeof(digits));
    while (n > 0U) put(digits[--n]);
}

void console_hex(uint32_t value, uint32_t digits) {
    static const char hex[] = "0123456789abcdef";
    if (!P10_ASSERT(digits >= 1U && digits <= 8U)) return;
    for (uint32_t i = digits; i > 0U; i--) put(hex[(value >> (4U * (i - 1U))) & 0xFU]);
}

void console_flush(void) {
    for (uint32_t i = 0; i < WAIT_MS && console_open() && tud_cdc_write_available() < CFG_TUD_CDC_TX_BUFSIZE; i++) {
        (void)tud_cdc_write_flush();
        console_wait(1);
    }
    console_wait(GONE_MS);
}

void console_show_log(void) {
    const uint32_t end = kept.end;
    for (uint32_t i = end > LOG_SIZE ? end - LOG_SIZE : 0U; i < end; i++) send(kept.text[i % LOG_SIZE]);
    console_flush();
}
