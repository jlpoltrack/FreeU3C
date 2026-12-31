#include "mode_xbox.h"

#include "bytes.h"

#define ID_INPUT 0x01U
#define ID_GUIDE 0x02U
#define ID_RUMBLE 0x03U
#define ID_BATTERY 0x04U
#define BATTERY_MS 60000U /* sent this often, and when it changes */

/* In all descriptors. Needs logical minimum 0. */
#define RUMBLE \
    0x05, 0x0F, 0x09, 0x21, 0x85, ID_RUMBLE, 0xA1, 0x02, /*  Physical input device: set effect, report 3 */ \
    0x09, 0x97, 0x75, 0x04, 0x91, 0x02,                 /*     DC enable actuators */ \
    0x25, 0x00, 0x91, 0x03,                             /*     padding */ \
    0x09, 0x70, 0x25, 0x64, 0x75, 0x08, 0x95, 0x04, 0x91, 0x02, /* Magnitude 0..100: two triggers, strong, weak */ \
    0x26, 0xFF, 0x00, 0x95, 0x01,                       /*     0..255 */ \
    0x09, 0x50, 0x91, 0x02,                             /*     Duration */ \
    0x09, 0xA7, 0x91, 0x02,                             /*     Start delay */ \
    0x09, 0x7C, 0x91, 0x02, 0xC0                        /*     Loop count */

/* The end of the Bluetooth Classic ones. */
#define RUMBLE_AND_BATTERY \
    RUMBLE, \
    0x05, 0x06, 0x09, 0x20, 0x85, ID_BATTERY, 0x81, 0x02, /* Battery strength, report 4 */ \
    0xC0

const uint8_t xbox_bt_descriptor[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, ID_INPUT, /* Gamepad, report 1 */
    0x15, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00,           /*   0..65535 */
    0x75, 0x10, 0x95, 0x04,                             /*   4 x 16 bits */
    0x09, 0x30, 0x09, 0x31, 0x09, 0x33, 0x09, 0x34,     /*   X, Y, Rx, Ry */
    0x81, 0x02,                                         /*   Input */
    0x26, 0xFF, 0x03, 0x95, 0x01,                       /*   0..1023 */
    0x75, 0x0A, 0x09, 0x32, 0x81, 0x02,                 /*   Z: left trigger, 10 bits */
    0x75, 0x06, 0x81, 0x03,                             /*   padding */
    0x75, 0x0A, 0x09, 0x35, 0x81, 0x02,                 /*   Rz: right trigger, 10 bits */
    0x75, 0x06, 0x81, 0x03,                             /*   padding */
    0x09, 0x39, 0x15, 0x01, 0x25, 0x08,                 /*   Hat, 1..8, 0 = released */
    0x35, 0x00, 0x46, 0x3B, 0x01, 0x65, 0x14,           /*   0..315 degrees */
    0x75, 0x04, 0x81, 0x42,                             /*   Input, null state */
    0x15, 0x00, 0x25, 0x00, 0x45, 0x00, 0x65, 0x00,     /*   units off */
    0x81, 0x03,                                         /*   padding */
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0A, 0x25, 0x01,     /*   Buttons 1..10 */
    0x75, 0x01, 0x95, 0x0A, 0x81, 0x02,                 /*   Input */
    0x75, 0x06, 0x95, 0x01, 0x81, 0x03,                 /*   padding */
    0x05, 0x01, 0x09, 0x80, 0x85, ID_GUIDE, 0xA1, 0x00, /*   System control, report 2 */
    0x09, 0x85, 0x75, 0x01, 0x81, 0x02,                 /*     Main menu: the guide button */
    0x75, 0x07, 0x81, 0x03, 0xC0,                       /*     padding */
    RUMBLE_AND_BATTERY};
const uint16_t xbox_bt_descriptor_len = sizeof(xbox_bt_descriptor);

/* Elite Series 2. Hosts read it by its IDs and size, so what they use sits where a real one has it
 * (docs/firmware.md). Only 1 byte of SDP_MAX is left. */
const uint8_t elite_bt_descriptor[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, ID_INPUT, /* Gamepad, report 1 */
    0x15, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00,           /*   0..65535 */
    0x75, 0x10, 0x95, 0x04,                             /*   4 x 16 bits */
    0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35,     /*   X, Y, Z, Rz: sticks */
    0x81, 0x02,                                         /*   Input */
    0x05, 0x02, 0x26, 0xFF, 0x03, 0x95, 0x01,           /*   Simulation controls, 0..1023 */
    0x75, 0x0A, 0x09, 0xC5, 0x81, 0x02,                 /*   Brake: left trigger, 10 bits */
    0x75, 0x06, 0x81, 0x03,                             /*   padding */
    0x75, 0x0A, 0x09, 0xC4, 0x81, 0x02,                 /*   Accelerator: right trigger, 10 bits */
    0x75, 0x06, 0x81, 0x03,                             /*   padding */
    0x05, 0x01, 0x09, 0x39, 0x15, 0x01, 0x25, 0x08,     /*   Hat, 1..8, 0 = released */
    0x75, 0x04, 0x81, 0x42,                             /*   Input, null state */
    0x15, 0x00, 0x81, 0x03,                             /*   padding */
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0F, 0x25, 0x01,     /*   Buttons 1..15 */
    0x75, 0x01, 0x95, 0x0F, 0x81, 0x02,                 /*   Input */
    0x95, 0x01, 0x81, 0x03,                             /*   padding */
    0x05, 0x0C, 0x0A, 0x24, 0x02, 0x81, 0x02,           /*   Consumer: AC Back, the View button again */
    0x95, 0x07, 0x81, 0x03,                             /*   padding */
    0x0A, 0x81, 0x00, 0x25, 0x0F, 0x75, 0x04, 0x95, 0x01, /* Assign Selection: the paddles, P1 in bit 0 */
    0x81, 0x02, 0x81, 0x03,                             /*   Input, padding */
    0x05, 0x09, 0x19, 0x15, 0x29, 0x18, 0x25, 0x01,     /*   Buttons 21..24: the paddles again */
    0x75, 0x01, 0x95, 0x04, 0x81, 0x02, 0x81, 0x03,     /*   Input, padding */
    0x05, 0x0C, 0x0A, 0x85, 0x00, 0x26, 0xFF, 0x00,     /*   Order Movie: the pad's own profile. Always 0 */
    0x75, 0x08, 0x95, 0x01, 0x81, 0x02,                 /*   Input */
    0x95, 0x13, 0x81, 0x03,                             /*   19 unused bytes */
    0x25, 0x01, 0x95, 0x01,                             /*   as the rest expects */
    0x05, 0x0C, 0x09, 0x01, 0x85, ID_GUIDE, 0xA1, 0x01, /*   Consumer control, report 2 */
    0x0A, 0x23, 0x02, 0x75, 0x01, 0x81, 0x02,           /*     AC Home: the guide button */
    0x75, 0x07, 0x81, 0x03, 0xC0,                       /*     padding */
    RUMBLE_AND_BATTERY};
const uint16_t elite_bt_descriptor_len = sizeof(elite_bt_descriptor);

/* Both Bluetooth LE ones, up to the Share button. The battery has a service of its own there. */
#define LE_GAMEPAD \
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, ID_INPUT, /* Gamepad, report 1 */ \
    0x15, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00,           /*   0..65535 */ \
    0x75, 0x10, 0x95, 0x04,                             /*   4 x 16 bits */ \
    0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35,     /*   X, Y, Z, Rz: sticks */ \
    0x81, 0x02,                                         /*   Input */ \
    0x05, 0x02, 0x26, 0xFF, 0x03, 0x95, 0x01,           /*   Simulation controls, 0..1023 */ \
    0x75, 0x0A, 0x09, 0xC5, 0x81, 0x02,                 /*   Brake: left trigger, 10 bits */ \
    0x75, 0x06, 0x81, 0x03,                             /*   padding */ \
    0x75, 0x0A, 0x09, 0xC4, 0x81, 0x02,                 /*   Accelerator: right trigger, 10 bits */ \
    0x75, 0x06, 0x81, 0x03,                             /*   padding */ \
    0x05, 0x01, 0x09, 0x39, 0x15, 0x01, 0x25, 0x08,     /*   Hat, 1..8, 0 = released */ \
    0x35, 0x00, 0x46, 0x3B, 0x01, 0x65, 0x14,           /*   0..315 degrees */ \
    0x75, 0x04, 0x81, 0x42,                             /*   Input, null state */ \
    0x15, 0x00, 0x45, 0x00, 0x65, 0x00, 0x81, 0x03,     /*   units off, padding */ \
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0F, 0x25, 0x01,     /*   Buttons 1..15 */ \
    0x75, 0x01, 0x95, 0x0F, 0x81, 0x02,                 /*   Input */ \
    0x95, 0x01, 0x81, 0x03,                             /*   padding */ \
    0x05, 0x0C, 0x0A, 0xB2, 0x00, 0x81, 0x02,           /*   Consumer: Record, the Share button */ \
    0x95, 0x07, 0x81, 0x03                              /*   padding */

const uint8_t xbox_le_descriptor[] = {LE_GAMEPAD, 0x95, 0x01, RUMBLE, 0xC0};
const uint16_t xbox_le_descriptor_len = sizeof(xbox_le_descriptor);

const uint8_t elite_le_descriptor[] = {
    LE_GAMEPAD,
    0x0A, 0x85, 0x00, 0x26, 0xFF, 0x00,                 /*   Order Movie: the pad's own profile. Always 0 */
    0x75, 0x08, 0x95, 0x01, 0x81, 0x02,                 /*   Input */
    0x0A, 0x99, 0x00, 0x25, 0x0F, 0x75, 0x04, 0x81, 0x02, 0x81, 0x03, /* Its trigger locks. Always 0; padding */
    0x0A, 0x81, 0x00, 0x81, 0x02, 0x81, 0x03,           /*   Assign Selection: the paddles, P1 in bit 0; padding */
    0x25, 0x01,                                         /*   as the rest expects */
    RUMBLE, 0xC0};
const uint16_t elite_le_descriptor_len = sizeof(elite_le_descriptor);

typedef struct {
    pad_button_t pad;
    uint16_t bit;
} map_t;

static uint32_t map_buttons(const map_t *map, uint32_t count, uint32_t buttons) {
    uint32_t bits = 0;
    for (uint32_t i = 0; i < count; i++) {
        if ((buttons & PAD_BIT(map[i].pad)) != 0U) bits |= map[i].bit;
    }
    return bits;
}

static bool held(const pad_input_t *in, pad_button_t b) {
    return (in->buttons & PAD_BIT(b)) != 0U;
}

static void build_usb(const pad_input_t *in, pad_report_t *out) {
    static const map_t map[] = {
        {PAD_UP, 0x0001},   {PAD_DOWN, 0x0002},  {PAD_LEFT, 0x0004}, {PAD_RIGHT, 0x0008}, {PAD_PLUS, 0x0010},
        {PAD_MINUS, 0x0020}, {PAD_L3, 0x0040},   {PAD_R3, 0x0080},   {PAD_L, 0x0100},     {PAD_R, 0x0200},
        {PAD_HOME, 0x0400}, {PAD_B, 0x1000},     {PAD_A, 0x2000},    {PAD_Y, 0x4000},     {PAD_X, 0x8000}};
    uint8_t *d = out->data;
    fill_bytes(d, 0, XBOX_USB_REPORT_SIZE);
    d[1] = XBOX_USB_REPORT_SIZE;
    put_u16(&d[2], map_buttons(map, sizeof(map) / sizeof(map[0]), in->buttons));
    d[4] = in->lt;
    d[5] = in->rt;
    put_s16(&d[6], in->lx);
    put_s16(&d[8], -in->ly); /* here up is positive */
    put_s16(&d[10], in->rx);
    put_s16(&d[12], -in->ry);
    out->len = XBOX_USB_REPORT_SIZE;
}

/* 0 to 255 stretched to 0 to 1023. */
static uint32_t travel10(uint8_t v) {
    return ((uint32_t)v << 2) | ((uint32_t)v >> 6);
}

/* Bytes 0 to 13, the same in all Bluetooth reports. */
static void build_bt_start(const pad_input_t *in, uint8_t *d) {
    d[0] = ID_INPUT;
    put_u16(&d[1], (uint32_t)(in->lx + 32768));
    put_u16(&d[3], (uint32_t)(in->ly + 32768));
    put_u16(&d[5], (uint32_t)(in->rx + 32768));
    put_u16(&d[7], (uint32_t)(in->ry + 32768));
    put_u16(&d[9], travel10(in->lt));
    put_u16(&d[11], travel10(in->rt));
    const uint32_t hat = pad_hat(in->buttons);
    d[13] = hat == PAD_HAT_NONE ? 0U : (uint8_t)(hat + 1U);
}

static void build_bt(const pad_input_t *in, pad_report_t *out) {
    static const map_t map[] = {{PAD_B, 0x001}, {PAD_A, 0x002},     {PAD_Y, 0x004},    {PAD_X, 0x008},  {PAD_L, 0x010},
                                {PAD_R, 0x020}, {PAD_MINUS, 0x040}, {PAD_PLUS, 0x080}, {PAD_L3, 0x100}, {PAD_R3, 0x200}};
    build_bt_start(in, out->data);
    put_u16(&out->data[14], map_buttons(map, sizeof(map) / sizeof(map[0]), in->buttons));
    out->len = XBOX_BT_REPORT_SIZE;
}

static uint32_t elite_buttons(uint32_t buttons) {
    static const map_t map[] = {{PAD_B, 0x0001}, {PAD_A, 0x0002},     {PAD_Y, 0x0008},    {PAD_X, 0x0010},    {PAD_L, 0x0040},
                                {PAD_R, 0x0080}, {PAD_MINUS, 0x0400}, {PAD_PLUS, 0x0800}, {PAD_HOME, 0x1000}, {PAD_L3, 0x2000},
                                {PAD_R3, 0x4000}};
    return map_buttons(map, sizeof(map) / sizeof(map[0]), buttons);
}

/* P1 to P4, the upper right one first. */
static uint8_t paddles(uint32_t buttons) {
    static const map_t map[] = {{PAD_R4, 1}, {PAD_PR, 2}, {PAD_L4, 4}, {PAD_PL, 8}};
    return (uint8_t)map_buttons(map, sizeof(map) / sizeof(map[0]), buttons);
}

static void build_elite(const pad_input_t *in, pad_report_t *out) {
    uint8_t *d = out->data;
    fill_bytes(d, 0, ELITE_BT_REPORT_SIZE);
    build_bt_start(in, d);
    put_u16(&d[14], elite_buttons(in->buttons));
    d[16] = held(in, PAD_MINUS) ? 1U : 0U; /* where a real one has it; some hosts read button 11 instead */
    d[17] = paddles(in->buttons); /* SDL, Steam, xpadneo */
    d[18] = d[17]; /* Android, Linux without xpadneo */
    out->len = ELITE_BT_REPORT_SIZE;
}

static void build_le(const pad_input_t *in, bool elite, pad_report_t *out) {
    uint8_t *d = out->data;
    fill_bytes(d, 0, ELITE_LE_REPORT_SIZE);
    build_bt_start(in, d);
    put_u16(&d[14], elite_buttons(in->buttons));
    d[16] = held(in, PAD_CAPTURE) ? 1U : 0U;
    if (elite) d[19] = paddles(in->buttons);
    out->len = elite ? ELITE_LE_REPORT_SIZE : XBOX_LE_REPORT_SIZE;
}

/* Bits 0-1: level. Bits 2-3: runs on a battery pack. Bit 4: charging. Bit 7: on. */
static uint8_t battery_flags(const pad_state_t *s) {
    const uint32_t percent = s->battery_percent;
    const uint32_t level = percent > 70U ? 3U : (percent > 40U ? 2U : (percent > 15U ? 1U : 0U));
    return (uint8_t)(0x88U | (s->usb_power ? 0x10U : 0U) | level);
}

static bool battery_report(mode_xbox_t *x, const pad_state_t *s, pad_report_t *out) {
    const uint8_t flags = battery_flags(s);
    if (flags == x->battery_sent && s->ms - x->battery_ms < BATTERY_MS) return false;
    x->battery_sent = flags;
    x->battery_ms = s->ms;
    out->data[0] = ID_BATTERY;
    out->data[1] = flags;
    out->len = 2;
    return true;
}

bool xbox_next_report(mode_xbox_t *x, const mode_config_t *c, const pad_state_t *s, pad_report_t *out) {
    if (c->link == LINK_USB) {
        if (!report_pacer_due(&x->pacer, &s->in, s->ms, USB_STICK_MS)) return false;
        build_usb(&s->in, out);
        return true;
    }
    if (c->link == LINK_LE) {
        if (!report_pacer_due(&x->pacer, &s->in, s->ms, c->settings.bt_report_ms)) return false;
        build_le(&s->in, c->mode == MODE_ELITE, out);
        return true;
    }
    const bool guide = held(&s->in, PAD_HOME);
    if (guide != x->guide_sent) {
        x->guide_sent = guide;
        out->data[0] = ID_GUIDE;
        out->data[1] = guide ? 1U : 0U;
        out->len = 2;
        return true;
    }
    pad_input_t in = s->in;
    const bool elite = c->mode == MODE_ELITE;
    if (!elite) in.buttons &= ~PAD_BIT(PAD_HOME); /* sent above */
    if (!report_pacer_due(&x->pacer, &in, s->ms, c->settings.bt_report_ms)) return battery_report(x, s, out);
    if (elite) build_elite(&in, out);
    else build_bt(&in, out);
    return true;
}

static uint8_t from_percent(uint8_t percent) {
    return percent >= 100U ? 255U : (uint8_t)(percent * 255U / 100U);
}

void xbox_output(mode_config_t *c, const uint8_t *data, uint32_t len) {
    if (c->link == LINK_USB) {
        if (len >= 5U && data[0] == 0x00U && data[1] >= 5U) { /* rumble: 00 08 00 strong weak */
            c->effects.rumble_strong = data[3];
            c->effects.rumble_weak = data[4];
        } else if (len >= 3U && data[0] == 0x01U) { /* ring of light: 2..5 flash then on, 6..9 on */
            const uint32_t pattern = data[2];
            c->effects.lights_set = pattern >= 2U && pattern <= 9U;
            if (c->effects.lights_set) c->effects.player_lights = (uint8_t)(1U << ((pattern - 2U) & 3U));
        }
        return;
    }
    if (len < 6U || data[0] != ID_RUMBLE) return;
    c->effects.rumble_strong = (data[1] & 0x02U) != 0U ? from_percent(data[4]) : 0U;
    c->effects.rumble_weak = (data[1] & 0x01U) != 0U ? from_percent(data[5]) : 0U;
    /* Duration and pause in 10 ms, then repeats. A Mac sends 0.1 s at a time and may not send a stop. */
    c->effects.rumble_ms = len >= 9U ? ((uint32_t)data[6] + data[7]) * 10U * ((uint32_t)data[8] + 1U) : 0U;
}
