#include "mode_ds4.h"

#include "bytes.h"
#include "crc32.h"

#define ID_SHORT 0x01U
#define ID_FULL 0x11U
#define ID_USB_OUT 0x05U
#define FEATURE_CAL_USB 0x02U
#define FEATURE_CAL_BT 0x05U
#define FEATURE_PAIRING 0x12U
#define FEATURE_ADDRESS 0x81U
#define FEATURE_FIRMWARE 0xA3U
#define CAL_SIZE 37U
#define HIDP_INPUT 0xA1U /* the Bluetooth CRC also covers this header byte */
#define HIDP_OUTPUT 0xA2U
#define HIDP_FEATURE 0xA3U
#define USB_INTERVAL_MS 4U /* a real one reports at 250 Hz over USB */

/* Our own descriptors: hosts know this pad by its IDs, so only the report IDs and sizes must match. */
const uint8_t ds4_usb_descriptor[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, ID_SHORT, /* Gamepad, report 1 */
    0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35,     /*   X, Y, Z, Rz: sticks */
    0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x04, 0x81, 0x02,
    0x09, 0x39, 0x25, 0x07, 0x35, 0x00, 0x46, 0x3B, 0x01, 0x65, 0x14, /* hat */
    0x75, 0x04, 0x95, 0x01, 0x81, 0x42, 0x65, 0x00, 0x45, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0E, 0x25, 0x01, /* 14 buttons */
    0x75, 0x01, 0x95, 0x0E, 0x81, 0x02,
    0x06, 0x00, 0xFF, 0x09, 0x20, 0x25, 0x3F, 0x75, 0x06, 0x95, 0x01, 0x81, 0x02, /* 6-bit counter */
    0x05, 0x01, 0x09, 0x33, 0x09, 0x34, 0x26, 0xFF, 0x00, /* Rx, Ry: triggers */
    0x75, 0x08, 0x95, 0x02, 0x81, 0x02,
    0x06, 0x00, 0xFF, /* vendor page for the rest: ID, usage, byte count, kind */
    0x09, 0x21, 0x95, 0x36, 0x81, 0x02, /* 54 bytes: motion, battery, touch */
    0x85, ID_USB_OUT, 0x09, 0x22, 0x95, 0x1F, 0x91, 0x02,
    0x85, FEATURE_CAL_USB, 0x09, 0x24, 0x95, 0x24, 0xB1, 0x02,
    0x85, FEATURE_PAIRING, 0x09, 0x25, 0x95, 0x0F, 0xB1, 0x02,
    0x85, FEATURE_ADDRESS, 0x09, 0x26, 0x95, 0x06, 0xB1, 0x02,
    0x85, FEATURE_FIRMWARE, 0x09, 0x27, 0x95, 0x30, 0xB1, 0x02,
    0xC0};
const uint16_t ds4_usb_descriptor_len = sizeof(ds4_usb_descriptor);

const uint8_t ds4_bt_descriptor[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, ID_SHORT, /* Gamepad, report 1 */
    0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35,     /*   X, Y, Z, Rz: sticks */
    0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x04, 0x81, 0x02,
    0x09, 0x39, 0x25, 0x07, 0x35, 0x00, 0x46, 0x3B, 0x01, 0x65, 0x14, /* hat */
    0x75, 0x04, 0x95, 0x01, 0x81, 0x42, 0x65, 0x00, 0x45, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0E, 0x25, 0x01, /* 14 buttons */
    0x75, 0x01, 0x95, 0x0E, 0x81, 0x02,
    0x06, 0x00, 0xFF, 0x09, 0x20, 0x25, 0x3F, 0x75, 0x06, 0x95, 0x01, 0x81, 0x02, /* 6-bit counter */
    0x05, 0x01, 0x09, 0x33, 0x09, 0x34, 0x26, 0xFF, 0x00, /* Rx, Ry: triggers */
    0x75, 0x08, 0x95, 0x02, 0x81, 0x02,
    0x06, 0x00, 0xFF, /* vendor page for the rest: ID, usage, byte count, kind */
    0x85, ID_FULL, 0x09, 0x20, 0x95, 0x4D, 0x81, 0x02,
    0x09, 0x21, 0x91, 0x02,
    0x85, FEATURE_CAL_USB, 0x09, 0x23, 0x95, 0x24, 0xB1, 0x02,
    0x85, FEATURE_CAL_BT, 0x09, 0x24, 0x95, 0x28, 0xB1, 0x02,
    0x85, FEATURE_FIRMWARE, 0x09, 0x27, 0x95, 0x30, 0xB1, 0x02,
    0xC0};
const uint16_t ds4_bt_descriptor_len = sizeof(ds4_bt_descriptor);

static uint8_t axis8(int16_t v) {
    return (uint8_t)((uint32_t)(v + 32768) >> 8);
}

/* Bytes 0..8 of the data. Buttons go by position: the pad's B is at the bottom, so it is Cross. */
static void build_buttons(const pad_input_t *in, uint8_t counter, uint8_t *d) {
    static const pad_button_t order[14] = {PAD_Y,  PAD_B,     PAD_A,    PAD_X,  PAD_L,  PAD_R,    PAD_ZL,
                                           PAD_ZR, PAD_MINUS, PAD_PLUS, PAD_L3, PAD_R3, PAD_HOME, PAD_CAPTURE};
    uint32_t bits = pad_hat(in->buttons);
    for (uint32_t i = 0; i < 14U; i++) {
        if ((in->buttons & PAD_BIT(order[i])) != 0U) bits |= 1UL << (4U + i);
    }
    bits |= (uint32_t)(counter & 0x3FU) << 18;
    d[0] = axis8(in->lx);
    d[1] = axis8(in->ly);
    d[2] = axis8(in->rx);
    d[3] = axis8(in->ry);
    d[4] = (uint8_t)(bits & 0xFFU);
    d[5] = (uint8_t)((bits >> 8) & 0xFFU);
    d[6] = (uint8_t)((bits >> 16) & 0xFFU);
    d[7] = in->lt;
    d[8] = in->rt;
}

static int32_t negate(int16_t v) {
    return v == INT16_MIN ? INT16_MAX : -v;
}

/* The 32 data bytes that USB and full Bluetooth reports share, then the touch data. */
static void build_common(const pad_state_t *s, uint8_t counter, uint8_t *d, uint32_t touch_reports) {
    build_buttons(&s->in, counter, d);
    put_u16(&d[9], (s->ms * 375U / 2U) & 0xFFFFU); /* 16/3 us units */
    d[11] = s->sensor; /* a real one has its temperature here, which hosts ignore */
    const int16_t *const source[2] = {s->motion.gyro, s->motion.accel};
    for (uint32_t i = 0; i < 2U; i++) { /* axis change as in SDL's Switch driver */
        put_s16(&d[12U + 6U * i], negate(source[i][1]));
        put_s16(&d[14U + 6U * i], source[i][2]);
        put_s16(&d[16U + 6U * i], negate(source[i][0]));
    }
    fill_bytes(&d[24], 0, 8);
    d[29] = (uint8_t)(s->battery_percent / 10U) | (s->usb_power ? 0x10U : 0U);
    d[32] = 0; /* no touch reports; the points are still marked as not touched */
    fill_bytes(&d[33], 0, 9U * touch_reports);
    for (uint32_t i = 0; i < touch_reports; i++) {
        d[34U + 9U * i] = 0x80;
        d[38U + 9U * i] = 0x80;
    }
}

/* CRC over the Bluetooth header byte and the report, stored in the report's last 4 bytes. */
static void sign(uint8_t header, uint8_t *report, uint32_t len) {
    const uint32_t crc = crc32_update(crc32_update(CRC32_START, &header, 1), report, len - 4U);
    put_u32(&report[len - 4U], ~crc);
}

bool ds4_next_report(mode_ds4_t *d, const mode_config_t *c, const pad_state_t *s, pad_report_t *out) {
    if (c->link == LINK_BT && !d->full) {
        if (!report_pacer_due(&d->pacer, &s->in, s->ms, c->settings.bt_report_ms)) return false;
        out->data[0] = ID_SHORT;
        build_buttons(&s->in, d->counter++, &out->data[1]);
        out->len = DS4_BT_SHORT_SIZE;
        return true;
    }
    const uint32_t interval = c->link == LINK_USB ? USB_INTERVAL_MS : c->settings.bt_report_ms;
    if (d->started && s->ms - d->sent_ms < interval) return false;
    d->started = true;
    d->sent_ms = s->ms;
    fill_bytes(out->data, 0, PAD_REPORT_MAX);
    if (c->link == LINK_USB) {
        out->data[0] = ID_SHORT;
        build_common(s, d->counter++, &out->data[1], 3);
        out->len = DS4_USB_REPORT_SIZE;
        return true;
    }
    out->data[0] = ID_FULL;
    out->data[1] = 0xC0;
    build_common(s, d->counter++, &out->data[3], 4);
    sign(HIDP_INPUT, out->data, DS4_BT_FULL_SIZE);
    out->len = DS4_BT_FULL_SIZE;
    return true;
}

void ds4_output(mode_ds4_t *d, mode_config_t *c, const uint8_t *data, uint32_t len) {
    uint32_t at = 1;
    if (c->link == LINK_USB) {
        if (len < 11U || data[0] != ID_USB_OUT) return;
    } else {
        if (len != DS4_BT_FULL_SIZE || data[0] != ID_FULL) return;
        const uint8_t header = HIDP_OUTPUT;
        const uint32_t crc = ~crc32_update(crc32_update(CRC32_START, &header, 1), data, len - 4U);
        const uint32_t sent = get_u16le(&data[len - 4U]) | ((uint32_t)get_u16le(&data[len - 2U]) << 16);
        if (crc != sent) return;
        d->full = true;
        at = 3;
    }
    if ((data[at] & 0x01U) != 0U) { /* motors valid */
        c->effects.rumble_weak = data[at + 3U];
        c->effects.rumble_strong = data[at + 4U];
    }
}

/* Calibration that makes a host read our raw motion values as 16.384 per degree/s and 4096 per g. */
static void build_calibration(uint8_t *out, bool usb) {
    static const int16_t gyro = 8847; /* raw value at 540 degrees/s */
    fill_bytes(out, 0, CAL_SIZE);
    for (uint32_t i = 0; i < 6U; i++) {
        const bool plus = usb ? (i & 1U) == 0U : i < 3U; /* USB: plus, minus per axis; Bluetooth: 3 plus, 3 minus */
        put_s16(&out[7U + 2U * i], plus ? gyro : -gyro);
        put_s16(&out[23U + 2U * i], (i & 1U) == 0U ? 4096 : -4096);
    }
    put_u16(&out[19], 540);
    put_u16(&out[21], 540);
}

uint32_t ds4_get_feature(mode_ds4_t *d, const mode_config_t *c, uint8_t id, uint8_t *out, uint32_t size) {
    const bool usb = c->link == LINK_USB;
    const bool cal_bt = !usb && id == FEATURE_CAL_BT;
    const bool cal = cal_bt || id == FEATURE_CAL_USB; /* over Bluetooth too: some hosts ask for it */
    uint32_t len = 0;
    if (cal) len = cal_bt ? CAL_SIZE + 4U : CAL_SIZE;
    if (id == FEATURE_FIRMWARE) len = 49;
    if (usb && id == FEATURE_PAIRING) len = 16;
    if (usb && id == FEATURE_ADDRESS) len = 7;
    if (len == 0U || len > size) return 0;
    fill_bytes(out, 0, len);
    if (cal) build_calibration(out, !cal_bt);
    out[0] = id;
    if (id == FEATURE_FIRMWARE) {
        put_u16(&out[35], 0x0100); /* hardware and firmware version, only shown to the user */
        put_u16(&out[41], 0x0100);
    }
    if (id == FEATURE_PAIRING || id == FEATURE_ADDRESS) {
        for (uint32_t i = 0; i < 6U; i++) out[1U + i] = c->address[5U - i];
    }
    if (cal_bt) sign(HIDP_FEATURE, out, len);
    if (cal) d->full = true; /* reading either is how a host asks for full reports over Bluetooth */
    return len;
}
