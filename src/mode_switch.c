#include "mode_switch.h"

#include <stddef.h>

#include "bytes.h"
#include "switch_memory.h"

#define ID_REPLY 0x21U
#define ID_FULL 0x30U
#define ID_SIMPLE 0x3FU
#define ID_USB_REPLY 0x81U
#define OUT_COMMAND 0x01U
#define OUT_RUMBLE 0x10U
#define OUT_USB 0x80U
#define USB_INTERVAL_MS 8U
#define BT_INTERVAL_MIN_MS 8U
#define ACK 0x80U
#define READ_MAX 0x1DU

const uint8_t switch_bt_descriptor[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x06, 0x01, 0xFF,       /* Gamepad, vendor page */
    0x85, ID_REPLY, 0x09, 0x21, 0x75, 0x08, 0x95, 0x30, 0x81, 0x02,
    0x85, ID_FULL, 0x09, 0x30, 0x75, 0x08, 0x95, 0x30, 0x81, 0x02,
    0x85, 0x31, 0x09, 0x31, 0x75, 0x08, 0x96, 0x69, 0x01, 0x81, 0x02,
    0x85, 0x32, 0x09, 0x32, 0x75, 0x08, 0x96, 0x69, 0x01, 0x81, 0x02,
    0x85, 0x33, 0x09, 0x33, 0x75, 0x08, 0x96, 0x69, 0x01, 0x81, 0x02,
    0x85, ID_SIMPLE, 0x05, 0x09, 0x19, 0x01, 0x29, 0x10,        /* simple report: 16 buttons */
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x10, 0x81, 0x02,
    0x05, 0x01, 0x09, 0x39, 0x15, 0x00, 0x25, 0x07,             /* hat */
    0x75, 0x04, 0x95, 0x01, 0x81, 0x42,
    0x05, 0x09, 0x75, 0x04, 0x95, 0x01, 0x81, 0x01,             /* padding */
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x33, 0x09, 0x34, /* sticks */
    0x16, 0x00, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00, 0x75, 0x10, 0x95, 0x04, 0x81, 0x02,
    0x06, 0x01, 0xFF,                                           /* output reports */
    0x85, OUT_COMMAND, 0x09, 0x01, 0x75, 0x08, 0x95, 0x30, 0x91, 0x02,
    0x85, OUT_RUMBLE, 0x09, 0x10, 0x75, 0x08, 0x95, 0x30, 0x91, 0x02,
    0x85, 0x11, 0x09, 0x11, 0x75, 0x08, 0x95, 0x30, 0x91, 0x02,
    0x85, 0x12, 0x09, 0x12, 0x75, 0x08, 0x95, 0x30, 0x91, 0x02,
    0xC0};
const uint16_t switch_bt_descriptor_len = sizeof(switch_bt_descriptor);

const uint8_t switch_usb_descriptor[] = {
    0x05, 0x01, 0x15, 0x00, 0x09, 0x04, 0xA1, 0x01,             /* Joystick */
    0x85, ID_FULL, 0x05, 0x01, 0x05, 0x09, 0x19, 0x01, 0x29, 0x0A,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0A, 0x55, 0x00, 0x65, 0x00, 0x81, 0x02,
    0x05, 0x09, 0x19, 0x0B, 0x29, 0x0E, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x04, 0x81, 0x02,
    0x75, 0x01, 0x95, 0x02, 0x81, 0x03,
    0x0B, 0x01, 0x00, 0x01, 0x00, 0xA1, 0x00,                   /* sticks */
    0x0B, 0x30, 0x00, 0x01, 0x00, 0x0B, 0x31, 0x00, 0x01, 0x00,
    0x0B, 0x32, 0x00, 0x01, 0x00, 0x0B, 0x35, 0x00, 0x01, 0x00,
    0x15, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00, 0x75, 0x10, 0x95, 0x04, 0x81, 0x02, 0xC0,
    0x0B, 0x39, 0x00, 0x01, 0x00, 0x15, 0x00, 0x25, 0x07, 0x35, 0x00, 0x46, 0x3B, 0x01, 0x65, 0x14, /* hat */
    0x75, 0x04, 0x95, 0x01, 0x81, 0x02,
    0x05, 0x09, 0x19, 0x0F, 0x29, 0x12, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x04, 0x81, 0x02,
    0x75, 0x08, 0x95, 0x34, 0x81, 0x03,
    0x06, 0x00, 0xFF,                                           /* vendor reports */
    0x85, ID_REPLY, 0x09, 0x01, 0x75, 0x08, 0x95, 0x3F, 0x81, 0x03,
    0x85, ID_USB_REPLY, 0x09, 0x02, 0x75, 0x08, 0x95, 0x3F, 0x81, 0x03,
    0x85, OUT_COMMAND, 0x09, 0x03, 0x75, 0x08, 0x95, 0x3F, 0x91, 0x83,
    0x85, OUT_RUMBLE, 0x09, 0x04, 0x75, 0x08, 0x95, 0x3F, 0x91, 0x83,
    0x85, OUT_USB, 0x09, 0x05, 0x75, 0x08, 0x95, 0x3F, 0x91, 0x83,
    0x85, 0x82, 0x09, 0x06, 0x75, 0x08, 0x95, 0x3F, 0x91, 0x83,
    0xC0};
const uint16_t switch_usb_descriptor_len = sizeof(switch_usb_descriptor);

void switch_start(mode_switch_t *w, pad_link_t link) {
    *w = (mode_switch_t){.report_mode = link == LINK_BT ? ID_SIMPLE : 0U};
}

/* Bytes 3..5 of a full report. */
static uint32_t full_buttons(uint32_t b) {
    static const uint8_t order[24] = {/* bit number for each: right, shared, left */
        PAD_Y, PAD_X, PAD_B, PAD_A, 0xFF, 0xFF, PAD_R, PAD_ZR,
        PAD_MINUS, PAD_PLUS, PAD_R3, PAD_L3, PAD_HOME, PAD_CAPTURE, 0xFF, 0xFF,
        PAD_DOWN, PAD_UP, PAD_RIGHT, PAD_LEFT, 0xFF, 0xFF, PAD_L, PAD_ZL};
    uint32_t bits = 0;
    for (uint32_t i = 0; i < 24U; i++) {
        if (order[i] < (uint8_t)PAD_BUTTONS && (b & PAD_BIT(order[i])) != 0U) bits |= 1UL << i;
    }
    return bits;
}

static void put_stick(uint8_t *d, int32_t x, int32_t up) {
    const uint32_t a = (uint32_t)(SWITCH_STICK_CENTRE + x * SWITCH_STICK_TRAVEL / 32767);
    const uint32_t b = (uint32_t)(SWITCH_STICK_CENTRE + up * SWITCH_STICK_TRAVEL / 32767);
    d[0] = (uint8_t)(a & 0xFFU);
    d[1] = (uint8_t)((a >> 8) | ((b & 0xFU) << 4));
    d[2] = (uint8_t)(b >> 4);
}

/* Bytes 1..12, common to every report but the simple one. */
static void put_header(const pad_state_t *s, uint8_t *d) {
    const uint32_t level = s->battery_percent > 50U ? 8U : (s->battery_percent > 20U ? 6U : (s->battery_percent > 5U ? 4U : 2U));
    const uint32_t buttons = full_buttons(s->in.buttons);
    d[1] = (uint8_t)((s->ms / 5U) & 0xFFU);
    d[2] = (uint8_t)((level << 4) | (s->usb_power ? 0x11U : 0x00U));
    d[3] = (uint8_t)(buttons & 0xFFU);
    d[4] = (uint8_t)((buttons >> 8) & 0xFFU);
    d[5] = (uint8_t)((buttons >> 16) & 0xFFU);
    put_stick(&d[6], s->in.lx, -s->in.ly);
    put_stick(&d[9], s->in.rx, -s->in.ry);
    d[12] = 0x80;
}

static void build_simple(const pad_state_t *s, pad_report_t *out) {
    static const uint8_t order[14] = {PAD_B, PAD_A, PAD_Y, PAD_X, PAD_L, PAD_R, PAD_ZL, PAD_ZR,
                                      PAD_MINUS, PAD_PLUS, PAD_L3, PAD_R3, PAD_HOME, PAD_CAPTURE};
    uint32_t bits = 0;
    for (uint32_t i = 0; i < 14U; i++) {
        if ((s->in.buttons & PAD_BIT(order[i])) != 0U) bits |= 1UL << i;
    }
    uint8_t *d = out->data;
    d[0] = ID_SIMPLE;
    put_u16(&d[1], bits);
    d[3] = (uint8_t)pad_hat(s->in.buttons);
    put_u16(&d[4], (uint32_t)(s->in.lx + 32768));
    put_u16(&d[6], (uint32_t)(s->in.ly + 32768));
    put_u16(&d[8], (uint32_t)(s->in.rx + 32768));
    put_u16(&d[10], (uint32_t)(s->in.ry + 32768));
    out->len = 12;
}

static void build_reply(mode_switch_t *w, const pad_state_t *s, pad_report_t *out) {
    const switch_reply_t *r = &w->replies[0];
    out->data[0] = r->id;
    if (r->id == ID_USB_REPLY) {
        out->data[1] = r->code;
        copy_bytes(&out->data[2], r->data, SWITCH_REPLY_DATA);
    } else {
        put_header(s, out->data);
        out->data[13] = r->ack;
        out->data[14] = r->code;
        copy_bytes(&out->data[15], r->data, SWITCH_REPLY_DATA - 1U);
    }
    w->reply_count--;
    for (uint32_t i = 0; i < w->reply_count; i++) w->replies[i] = w->replies[i + 1U];
}

static void build_full(mode_switch_t *w, const pad_state_t *s, pad_report_t *out) {
    out->data[0] = ID_FULL;
    put_header(s, out->data);
    w->history[2] = w->history[1];
    w->history[1] = w->history[0];
    w->history[0] = s->motion;
    if (!w->motion_on) return;
    for (uint32_t i = 0; i < 3U; i++) {
        for (uint32_t axis = 0; axis < 3U; axis++) {
            put_s16(&out->data[13U + 12U * i + 2U * axis], w->history[i].accel[axis]);
            put_s16(&out->data[19U + 12U * i + 2U * axis], w->history[i].gyro[axis]);
        }
    }
}

bool switch_next_report(mode_switch_t *w, const mode_config_t *c, const pad_state_t *s, pad_report_t *out) {
    fill_bytes(out->data, 0, PAD_REPORT_MAX);
    out->len = c->link == LINK_USB ? SWITCH_USB_REPORT_SIZE : SWITCH_BT_REPORT_SIZE;
    if (w->reply_count > 0U) {
        build_reply(w, s, out);
        return true;
    }
    const uint32_t wanted = c->settings.bt_report_ms > BT_INTERVAL_MIN_MS ? c->settings.bt_report_ms : BT_INTERVAL_MIN_MS;
    if (w->report_mode == ID_SIMPLE) { /* sent on changes, also of the sticks: a host may never ask for full reports */
        if (!report_pacer_due(&w->simple, &s->in, s->ms, wanted)) return false;
        build_simple(s, out);
        return true;
    }
    if (w->report_mode != ID_FULL) return false;
    if (s->ms - w->sent_ms < (c->link == LINK_USB ? USB_INTERVAL_MS : wanted)) return false;
    w->sent_ms = s->ms;
    build_full(w, s, out);
    return true;
}

static switch_reply_t *new_reply(mode_switch_t *w, uint8_t id, uint8_t code) {
    if (w->reply_count >= SWITCH_REPLIES) return NULL; /* the host sends the next one after our answer */
    switch_reply_t *r = &w->replies[w->reply_count++];
    *r = (switch_reply_t){.id = id, .ack = ACK, .code = code};
    return r;
}

static void device_info(const mode_config_t *c, switch_reply_t *r) {
    r->ack = 0x82;
    r->data[0] = 0x04; /* firmware 4.33 */
    r->data[1] = 0x21;
    r->data[2] = 0x03; /* Pro Controller */
    r->data[3] = 0x02;
    copy_bytes(&r->data[4], c->address, 6);
    r->data[10] = 0x01;
    r->data[11] = 0x01; /* use the colours in memory */
}

static void subcommand(mode_switch_t *w, mode_config_t *c, const uint8_t *cmd, uint32_t len) {
    const uint8_t arg = len > 1U ? cmd[1] : 0U;
    switch_reply_t *r = new_reply(w, ID_REPLY, cmd[0]);
    if (r == NULL) return;
    switch (cmd[0]) {
        case 0x01: /* pairing by cable: not supported, so say it is done */
            r->ack = 0x81;
            r->data[0] = 0x03;
            break;
        case 0x02: device_info(c, r); break;
        case 0x03: w->report_mode = arg == ID_SIMPLE ? ID_SIMPLE : ID_FULL; break;
        case 0x04: r->ack = 0x83; break;
        case 0x10: /* read memory */
            if (len < 6U || cmd[5] > READ_MAX) {
                r->ack = 0;
                break;
            }
            r->ack = 0x90;
            copy_bytes(r->data, &cmd[1], 5);
            switch_memory_read(get_u16le(&cmd[1]) | ((uint32_t)get_u16le(&cmd[3]) << 16), &r->data[5], cmd[5]);
            break;
        case 0x11: r->data[0] = 0x01; break; /* write memory: write-protected */
        case 0x21:                           /* NFC and infrared: none here. This is what a suspended unit answers */
            r->ack = 0xA0;
            r->data[0] = 0x01;
            r->data[2] = 0xFF;
            r->data[4] = 0x03;
            r->data[6] = 0x05;
            r->data[7] = 0x01;
            break;
        case 0x30:
            c->effects.lights_set = true;
            c->effects.player_lights = (uint8_t)((arg | (arg >> 4)) & 0xFU); /* flashing shows as on */
            break;
        case 0x31:
            r->ack = 0xB0;
            r->data[0] = c->effects.player_lights;
            break;
        case 0x40: w->motion_on = arg != 0U; break;
        case 0x48: w->rumble_on = arg != 0U; break;
        case 0x50: /* battery voltage, 3.8 V in 2.5 mV steps */
            r->ack = 0xD0;
            put_u16(r->data, 1520);
            break;
        default: break; /* plain acknowledgement */
    }
}

static void usb_command(mode_switch_t *w, const mode_config_t *c, uint8_t command) {
    if (command == 0x04U) { /* use USB only, no timeout: reports start */
        w->report_mode = ID_FULL;
        return;
    }
    if (command == 0U || command > 0x03U) return;
    switch_reply_t *r = new_reply(w, ID_USB_REPLY, command);
    if (r == NULL || command != 0x01U) return;
    r->data[1] = 0x03; /* Pro Controller, then the address, lowest byte first */
    for (uint32_t i = 0; i < 6U; i++) r->data[2U + i] = c->address[5U - i];
}

/* Strength 0..255 from one side's 4 bytes, using the stronger of its two tones. The codes 0..100 are
 * roughly logarithmic; these points come from the amplitude table in the protocol notes. */
static uint8_t rumble_level(const uint8_t *d) {
    static const uint8_t code_at[6] = {0, 4, 16, 32, 64, 100};
    static const uint8_t level_at[6] = {0, 0, 30, 59, 117, 255};
    const uint32_t high = (d[1] & 0xFEU) >> 1;
    const uint32_t low = d[3] > 0x40U ? (uint32_t)(d[3] - 0x40U) * 2U : 0U;
    const uint32_t code = high > low ? high : low;
    for (uint32_t i = 1; i < 6U; i++) {
        if (code > code_at[i]) continue;
        const uint32_t span = (uint32_t)code_at[i] - code_at[i - 1U];
        const uint32_t rise = (uint32_t)level_at[i] - level_at[i - 1U];
        return (uint8_t)(level_at[i - 1U] + rise * (code - code_at[i - 1U]) / span);
    }
    return 255;
}

void switch_output(mode_switch_t *w, mode_config_t *c, const uint8_t *data, uint32_t len) {
    if (len >= 2U && data[0] == OUT_USB && c->link == LINK_USB) {
        usb_command(w, c, data[1]);
        return;
    }
    if (len < 10U || (data[0] != OUT_COMMAND && data[0] != OUT_RUMBLE)) return;
    if (w->rumble_on) {
        c->effects.rumble_strong = rumble_level(&data[2]); /* left */
        c->effects.rumble_weak = rumble_level(&data[6]);
    }
    if (data[0] == OUT_COMMAND && len > 10U) subcommand(w, c, &data[10], len - 10U);
}
