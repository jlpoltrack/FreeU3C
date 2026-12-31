#include "usb_link.h"

#include <stddef.h>

#include "bytes.h"
#include "p10.h"
#include "pad_config.h"
#include "soc.h"
#include "tusb.h"
#include "usb_xinput.h"

#define EP_IN 0x81U
#define EP_OUT 0x02U
#define EP_SIZE 64U
/* Vendor request, without data, that enters the bootloader from every mode. */
#define BOOT_REQUEST 0xB0U
#define BOOT_VALUE 0x4F42U /* "BO" */
#define BOOT_INDEX 0x544FU /* "OT" */
#define POWER_MA 500U
#define MS_VENDOR_CODE 0x20U
#define MS_STRING_INDEX 0xEEU
#define XINPUT_CONFIG_SIZE 49U
#define HID_CONFIG_SIZE (TUD_CONFIG_DESC_LEN + TUD_HID_INOUT_DESC_LEN)

static mode_config_t *config;

static mode_identity_t identity(void) {
    return config->idle ? mode_idle_identity() : mode_identity(config->mode, LINK_USB);
}

static bool is_xinput(void) {
    return !config->idle && (config->mode == MODE_XBOX || config->mode == MODE_ELITE);
}

const uint8_t *tud_descriptor_device_cb(void) {
    static tusb_desc_device_t device;
    const mode_identity_t id = identity();
    const uint8_t class_code = is_xinput() ? 0xFFU : 0U;
    device = (tusb_desc_device_t){
        .bLength = sizeof(tusb_desc_device_t),
        .bDescriptorType = TUSB_DESC_DEVICE,
        .bcdUSB = 0x0200,
        .bDeviceClass = class_code,
        .bDeviceSubClass = class_code,
        .bDeviceProtocol = class_code,
        .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
        .idVendor = id.vid,
        .idProduct = id.pid,
        .bcdDevice = id.version,
        .iManufacturer = 1,
        .iProduct = 2,
        .iSerialNumber = config->mode == MODE_GENERIC ? 3U : 0U,
        .bNumConfigurations = 1,
    };
    return (const uint8_t *)&device;
}

static const uint8_t *xinput_configuration(void) {
    static const uint8_t descriptor[XINPUT_CONFIG_SIZE] = {
        9, TUSB_DESC_CONFIGURATION, XINPUT_CONFIG_SIZE, 0, 1, 1, 0, 0x80, POWER_MA / 2U,
        9, TUSB_DESC_INTERFACE, 0, 0, 2, 0xFF, 0x5D, 0x01, 0,
        17, 0x21, 0x00, 0x01, 0x01, 0x25, EP_IN, 0x14, 0, 0, 0, 0, 0x13, EP_OUT, 0x08, 0, 0, /* as in a wired Xbox 360 pad */
        7, TUSB_DESC_ENDPOINT, EP_IN, TUSB_XFER_INTERRUPT, 32, 0, 1,
        7, TUSB_DESC_ENDPOINT, EP_OUT, TUSB_XFER_INTERRUPT, 32, 0, 8};
    return descriptor;
}

const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    static uint8_t descriptor[HID_CONFIG_SIZE];
    static const uint8_t interval[MODE_COUNT] = {1, 1, 8, 4, 1};
    (void)index;
    if (is_xinput()) return xinput_configuration();
    const mode_identity_t id = identity();
    const uint8_t built[HID_CONFIG_SIZE] = {
        TUD_CONFIG_DESCRIPTOR(1, 1, 0, HID_CONFIG_SIZE, TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, POWER_MA),
        TUD_HID_INOUT_DESCRIPTOR(0, 0, HID_ITF_PROTOCOL_NONE, id.hid_len, EP_OUT, EP_IN, EP_SIZE, interval[config->mode])};
    copy_bytes(descriptor, built, HID_CONFIG_SIZE);
    return descriptor;
}

const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance) {
    (void)instance;
    return identity().hid;
}

static uint32_t put_text(uint16_t *out, const char *text, uint32_t max) {
    uint32_t len = 0;
    while (len < max && text[len] != '\0') {
        out[len] = (uint8_t)text[len];
        len++;
    }
    return len;
}

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    static const char hex[] = "0123456789ABCDEF";
    static uint16_t text[33]; /* header, then up to 32 characters */
    uint32_t len = 0;
    (void)langid;
    switch (index) {
        case 0:
            text[1] = 0x0409; /* English (US) */
            len = 1;
            break;
        case 1: len = put_text(&text[1], config->mode == MODE_SWITCH ? "Nintendo Co., Ltd." : "Open firmware", 32); break;
        case 2: /* the web page looks for the word "adapter" */
            len = put_text(&text[1], config->adapter && config->mode == MODE_GENERIC && !config->idle
                                         ? PAD_NAME " by adapter" : identity().name, 32);
            break;
        case 3:
            for (; len < 12U; len++) {
                const uint32_t byte = config->address[len / 2U];
                text[1U + len] = (uint8_t)hex[(len & 1U) == 0U ? byte >> 4 : byte & 0xFU];
            }
            break;
        case MS_STRING_INDEX: /* tells Windows to ask for the driver name below */
            if (!is_xinput()) return NULL;
            len = put_text(&text[1], "MSFT100", 32);
            text[1U + len++] = MS_VENDOR_CODE;
            break;
        default: return NULL;
    }
    text[0] = (uint16_t)(((uint32_t)TUSB_DESC_STRING << 8) | (2U * len + 2U));
    return text;
}

bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage, const tusb_control_request_t *request) {
    static const uint8_t compatible_id[40] = {40, 0, 0, 0, 0, 1, 4, 0, 1, 0, 0, 0, 0, 0, 0, 0,
                                              0, 1, 'X', 'U', 'S', 'B', '1', '0', 0, 0};
    static uint8_t reply[sizeof(compatible_id)];
    if (request->bRequest == BOOT_REQUEST && request->wValue == BOOT_VALUE && request->wIndex == BOOT_INDEX) {
        if (stage == CONTROL_STAGE_SETUP) return tud_control_status(rhport, request);
        if (stage == CONTROL_STAGE_ACK) config->effects.enter_bootloader = true;
        return true;
    }
    if (request->bRequest != MS_VENDOR_CODE || request->wIndex != 4U || !is_xinput()) return false;
    if (stage != CONTROL_STAGE_SETUP) return true;
    copy_bytes(reply, compatible_id, sizeof(reply));
    return tud_control_xfer(rhport, request, reply, sizeof(reply));
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type, uint8_t *buffer, uint16_t reqlen) {
    uint8_t report[EP_SIZE];
    (void)instance;
    if (type != HID_REPORT_TYPE_FEATURE) return 0;
    const uint32_t len = mode_get_feature(config, report_id, report, sizeof(report));
    if (len < 2U) return 0;
    const uint32_t data = len - 1U < reqlen ? len - 1U : reqlen;
    copy_bytes(buffer, &report[1], data); /* TinyUSB has already put the ID in */
    return (uint16_t)data;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type, const uint8_t *buffer, uint16_t bufsize) {
    uint8_t report[EP_SIZE + 1U];
    (void)instance;
    if (report_id == 0U) { /* from the OUT endpoint: the ID is still in the data */
        mode_output(config, buffer, bufsize);
        return;
    }
    if (bufsize > EP_SIZE) return;
    report[0] = report_id;
    copy_bytes(&report[1], buffer, bufsize);
    if (type == HID_REPORT_TYPE_OUTPUT) mode_output(config, report, bufsize + 1U);
    /* A refused feature report cannot be reported here; the web page reads the settings back. */
    if (type == HID_REPORT_TYPE_FEATURE && !mode_set_feature(config, report, bufsize + 1U)) return;
}

void tud_mount_cb(void) {
    config->link = LINK_USB;
    mode_reset_effects(config);
    (void)P10_ASSERT(mode_start(config->mode, LINK_USB)); /* the mode was checked at start */
}

uint32_t tusb_time_millis_api(void) {
    return soc_millis();
}

bool usb_link_start(mode_config_t *c) {
    if (!P10_ASSERT(c != NULL && c->mode < MODE_COUNT)) return false;
    config = c;
    xinput_start(c);
    const tusb_rhport_init_t init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL};
    return tusb_rhport_init(0, &init);
}

void usb_link_stop(void) {
    if (!tud_inited()) return;
    (void)tud_deinit(0);
}

bool usb_link_mounted(void) {
    return tud_inited() && tud_mounted();
}

bool usb_link_active(void) {
    return usb_link_mounted() && !tud_suspended();
}

void usb_link_wake_host(void) {
    if (usb_link_mounted() && tud_suspended()) (void)tud_remote_wakeup();
}

void usb_link_task(const pad_state_t *s) {
    static pad_report_t report;
    if (!P10_ASSERT(s != NULL) || !tud_inited()) return;
    usb_dcd_poll();
    tud_task();
    const bool ready = is_xinput() ? xinput_ready() : tud_hid_ready();
    if (!ready || !mode_next_report(config, s, &report)) return;
    const bool sent = is_xinput() ? xinput_send(report.data, report.len) : tud_hid_report(0, report.data, report.len);
    (void)P10_ASSERT(sent); /* it was ready just now */
}
