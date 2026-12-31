/* The Bluetooth link against a small simulated radio core sharing the same rings. */
#include <string.h>

#include "bt_link.h"
#include "check.h"
#include "sdp.h"

static uint8_t window[65536];
static bt_link_t l;
static mode_config_t c;
static pad_state_t s;
static bool deaf, refuse;
static uint8_t ops[4096], last[1024];
static uint32_t op_count, last_len;

static uint16_t get(uint32_t at) { return (uint16_t)(window[at] | window[at + 1] << 8); }
static void set(uint32_t at, uint32_t v) { window[at] = (uint8_t)v; window[at + 1] = (uint8_t)(v >> 8); }

static void event(uint8_t code, const uint8_t *data, uint32_t len) {
    uint32_t w = get(RADIO_RING_RX + 6);
    const uint32_t start = get(RADIO_RING_RX), end = get(RADIO_RING_RX + 2);
    for (uint32_t i = 0; i < len + 4; i++) {
        const uint8_t head[4] = {2, code, (uint8_t)len, (uint8_t)(len >> 8)};
        window[w] = i < 4 || data == NULL ? head[i % 4] : data[i - 4];
        w = w == end ? start : w + 1;
    }
    set(RADIO_RING_RX + 6, w);
}

/* Takes one command, as the radio core would, and confirms it. */
static bool radio_take(void) {
    const uint32_t start = get(RADIO_RING_TX), end = get(RADIO_RING_TX + 2);
    uint32_t at = get(RADIO_RING_TX + 4);
    if (deaf || at == get(RADIO_RING_TX + 6)) return false;
    uint8_t head[4];
    for (int i = 0; i < 4; i++, at = at == end ? start : at + 1) head[i] = window[at];
    last_len = head[2] | (uint32_t)head[3] << 8;
    for (uint32_t i = 0; i < last_len; i++, at = at == end ? start : at + 1) last[i] = window[at];
    set(RADIO_RING_TX + 4, at);
    ops[op_count++ % sizeof ops] = head[1];
    if (head[1] != 0xB0) event(6, (const uint8_t[]){head[1], refuse}, 2);
    return true;
}

static void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i++) {
        s.ms++;
        bt_link_task(&l, &c, &s);
        while (radio_take()) {}
    }
}

static void start(pad_mode_t mode, const uint8_t *known) {
    memset(window, 0, sizeof window);
    const uint16_t rx[4] = {0x1C00, 0x1FFF, 0x1C00, 0x1C00}, tx[4] = {0x4C80, 0x4FE0, 0x4C80, 0x4C80};
    for (uint32_t i = 0; i < 4; i++) { set(RADIO_RING_RX + 2 * i, rx[i]); set(RADIO_RING_TX + 2 * i, tx[i]); }
    deaf = refuse = false;
    op_count = 0;
    c = (mode_config_t){.mode = mode, .link = LINK_BT, .settings = settings_default(), .address = {0xE4, 0x17, 0xD8, 1, 2, 3}};
    s.ms = 0xFFFFFF00U; /* the clock wraps during the tests */
    s.in = (pad_input_t){0};
    CHECK(bt_link_start(&l, &c, window, known, s.ms));
}

static void test_setup(void) {
    static const uint8_t want[] = {4, 1, 0, 0x0C, 0x15, 0xA0, 3, 0x26, 0x42, 0x39, 0x79, 2, 2};
    start(MODE_SWITCH, NULL);
    run(100);
    CHECK(l.state == BT_VISIBLE && l.refused == 0 && op_count == sizeof want && memcmp(ops, want, sizeof want) == 0);
    CHECK(last_len == 1 && last[0] == 3);
    start(MODE_SWITCH, NULL);
    refuse = true;
    run(100);
    CHECK(l.state == BT_VISIBLE && l.refused == 12);
}

static void test_dead_radio(void) {
    start(MODE_GENERIC, NULL);
    deaf = true;
    run(2900);
    CHECK(l.state == BT_SETUP);
    run(200);
    CHECK(l.state == BT_FAILED);
    start(MODE_GENERIC, NULL);
    set(RADIO_RING_RX + 6, 0xFFFF); /* nonsense in the ring */
    run(1);
    CHECK(l.state == BT_FAILED);
}

static uint8_t pairing[BT_PAIRING_SIZE];

static void pair(pad_mode_t mode) {
    for (uint32_t i = 0; i < sizeof pairing; i++) pairing[i] = (uint8_t)(i + 1);
    start(mode, NULL);
    run(100);
    event(0x0E, NULL, 0);
    run(1);
    CHECK(ops[op_count - 1] == 0x28 && last_len == 1 && last[0] == 0);
    event(0x03, NULL, 0); /* the first try fails: visible again */
    run(1);
    CHECK(l.state == BT_VISIBLE && ops[op_count - 1] == 0x02 && last[0] == 3);
    event(0xB5, pairing, sizeof pairing);
    event(0xB0, NULL, 0);
    run(1);
    CHECK(l.state == BT_CONNECTED && l.pairing_changed && l.has_pairing && memcmp(l.pairing, pairing, sizeof pairing) == 0);
}

static void test_reports(void) {
    pair(MODE_GENERIC);
    CHECK(ops[op_count - 1] == 0xB0 && last_len == 13 && last[0] == 0xA1 && last[1] == 1);
    uint32_t before = op_count;
    run(50);
    CHECK(op_count == before);
    s.in.buttons = 1;
    run(1);
    CHECK(op_count == before + 1 && last[2] == 2); /* A is button 2 */
    event(0xB8, (const uint8_t[]){24, 0}, 2); /* 15 ms */
    run(1);
    before = op_count;
    for (uint32_t i = 0; i < 150; i++) { s.in.buttons ^= 1; run(1); }
    CHECK(op_count - before == 10);
    deaf = true; /* never two reports waiting in the ring */
    for (uint32_t i = 0; i < 100; i++) { s.in.buttons ^= 1; run(1); }
    deaf = false;
    before = op_count;
    while (radio_take()) {}
    CHECK(op_count - before == 1);
}

/* A report that can't be posted isn't lost: its button change would never be told again. */
static void test_report_kept(void) {
    pair(MODE_GENERIC);
    run(50);
    const uint32_t before = op_count, dropped = l.dropped;
    s.in.buttons = 1;
    s.ms++;
    l.unsent = false;
    window[RADIO_RING_TX + 7] ^= 0x80; /* nonsense in the pointer for one pass, as seen by the send only */
    l.drained_ms = s.ms;
    bt_link_task(&l, &c, &s);
    window[RADIO_RING_TX + 7] ^= 0x80;
    CHECK(op_count == before && l.unsent && l.dropped == dropped + 1U);
    run(1);
    CHECK(op_count == before + 1 && last[2] == 2 && !l.unsent);
    run(50);
    CHECK(op_count == before + 1);
}

static void control(const uint8_t *data, uint32_t len) {
    event(0xBC, data, len);
    s.in.buttons = 0;
    run(1);
}

static void test_control(void) {
    pair(MODE_GENERIC);
    run(20);
    control((const uint8_t[]){0x43, 2}, 2);
    CHECK(ops[op_count - 1] == 0xB2 && last_len == 1U + SETTINGS_REPORT_SIZE && last[0] == 0xA3 && last[1] == 2 && last[3] == 8);
    control((const uint8_t[]){0x43, 77}, 2);
    CHECK(last_len == 1 && last[0] == 2);
    control((const uint8_t[1U + SETTINGS_REPORT_SIZE]){0x53, 2, 4, 20, 1}, 1U + SETTINGS_REPORT_SIZE);
    CHECK(last_len == 1 && last[0] == 0 && c.settings.bt_report_ms == 20);
    control((const uint8_t[]){0x60}, 1);
    CHECK(last_len == 2 && last[0] == 0xA0 && last[1] == 1);
    control((const uint8_t[]){0x15}, 1);
    CHECK(!l.has_pairing && l.pairing_changed);
}

/* As a Mac's SET_REPORT really arrives: event B2, already answered by the radio core. */
static void test_set_report(void) {
    pair(MODE_GENERIC);
    run(20);
    const uint32_t before = op_count;
    event(0xB2, (const uint8_t[1U + SETTINGS_REPORT_SIZE]){0x53, 2, 4, 20, 1}, 1U + SETTINGS_REPORT_SIZE);
    run(1);
    CHECK(c.settings.bt_report_ms == 20 && c.effects.settings_changed);
    event(0xB2, (const uint8_t[]){0x53, 3, 'B', 'O', 'O', 'T', 0, 0, 0}, 9);
    event(0xB2, (const uint8_t[]){0x53}, 1);
    event(0xB2, (const uint8_t[]){0x53, 77, 1}, 3);
    run(1);
    CHECK(!c.effects.enter_bootloader && op_count == before); /* no answer to any */
    control((const uint8_t[]){0x53, 3, 'B', 'O', 'O', 'T', 0, 0, 0}, 9);
    CHECK(!c.effects.enter_bootloader && last_len == 1 && last[0] == 4);
}

static void test_outputs(void) {
    pair(MODE_SWITCH);
    event(0xB2, (const uint8_t[]){0xA2, 1, 0, 0, 1, 0x40, 0x40, 0, 1, 0x40, 0x40, 0x30, 1}, 13);
    run(2);
    CHECK(c.effects.player_lights == 1 && last[1] == 0x21 && last_len == 50);
    c.effects.rumble_weak = 100;
    event(0xB6, NULL, 0);
    run(1);
    CHECK(c.effects.rumble_weak == 0 && l.state == BT_RECONNECTING);
    event(0xB0, NULL, 0);
    run(1);
    CHECK(l.state == BT_CONNECTED);
    event(0x03, NULL, 0);
    run(1);
    CHECK(l.state == BT_RECONNECTING);
}

static void test_reconnect(void) {
    pair(MODE_GENERIC);
    start(MODE_GENERIC, pairing);
    run(100);
    CHECK(l.state == BT_RECONNECTING && ops[op_count - 1] == 0xB1 && last_len == 24);
    CHECK(memcmp(last, &pairing[6], 6) == 0 && last[6] == 0xC0 && last[7] == 0x12 && memcmp(&last[8], &pairing[12], 16) == 0);
    uint32_t before = op_count;
    event(0xB1, NULL, 0);
    run(299);
    CHECK(op_count == before);
    run(5);
    CHECK(op_count == before + 1 && ops[op_count - 1] == 0xB1);
    run(6100); /* no answer at all: tries again */
    CHECK(op_count == before + 2);
    event(0xB0, NULL, 0);
    run(1);
    CHECK(l.state == BT_CONNECTED);
    bt_link_stop(&l);
    before = op_count;
    while (radio_take()) {}
    CHECK(ops[before] == 2 && ops[before + 1] == 0x11);
    memset(pairing, 0xFF, sizeof pairing);
    start(MODE_GENERIC, pairing); /* blank flash is not a pairing */
    CHECK(!l.has_pairing);
}

/* A host that lost its key ends every call at once. */
static void test_rejected(void) {
    pair(MODE_GENERIC);
    start(MODE_GENERIC, pairing);
    run(100);
    for (int i = 0; i < 5; i++) { /* away: each call takes its 3 s, and that never counts */
        run(3000);
        event(0xB1, NULL, 0);
        run(310);
    }
    CHECK(l.state == BT_RECONNECTING && l.rejected == 0);
    for (int i = 0; i < 3; i++) {
        CHECK(l.state == BT_RECONNECTING);
        run(100);
        event(0xB1, NULL, 0);
        event(0xB6, NULL, 0); /* the same failure: counts once */
        run(310);
    }
    CHECK(l.state == BT_VISIBLE && l.has_pairing && !l.pairing_changed);
    CHECK(ops[op_count - 1] == 2 && last[0] == 3);
    const uint32_t before = op_count;
    run(10000);
    CHECK(op_count == before); /* no more calls */
    event(0xB5, pairing, sizeof pairing);
    event(0xB0, NULL, 0);
    run(3000);
    CHECK(l.state == BT_CONNECTED && l.pairing_changed && l.rejected == 0);
    event(0xB6, NULL, 0);
    run(5);
    CHECK(l.state == BT_RECONNECTING);
}

/* Walks one SDP element; returns its whole size, or 0 if it does not fit. */
static uint32_t element(const uint8_t *d, uint32_t len, uint32_t *head) {
    static const uint32_t fixed[5] = {1, 2, 4, 8, 16};
    if (len < 1) return 0;
    const uint32_t k = d[0] & 7U;
    uint32_t size = 0;
    *head = 1;
    if (d[0] == 0) size = 0;
    else if (k < 5) size = fixed[k];
    else if (k == 5 && len >= 2) { size = d[1]; *head = 2; }
    else if (k == 6 && len >= 3) { size = (uint32_t)(d[1] << 8 | d[2]); *head = 3; }
    else return 0;
    return *head + size <= len ? *head + size : 0;
}

static bool all_elements(const uint8_t *d, uint32_t len) {
    uint32_t head, stack[8][2] = {{0, len}}, depth = 1;
    while (depth > 0) {
        uint32_t *top = stack[depth - 1];
        if (top[0] == top[1]) { depth--; continue; }
        const uint32_t size = element(&d[top[0]], top[1] - top[0], &head);
        if (size == 0 || depth == 8) return false;
        const uint32_t at = top[0];
        top[0] += size;
        if (d[at] >> 3 == 6) { stack[depth][0] = at + head; stack[depth][1] = at + size; depth++; }
    }
    return true;
}

static void test_sdp(void) {
    uint8_t out[SDP_MAX];
    for (int m = 0; m < MODE_COUNT; m++) {
        const mode_identity_t id = mode_identity((pad_mode_t)m, LINK_BT);
        const uint32_t len = sdp_build(&id, out, sizeof out);
        CHECK(len > 0);
        if (len == 0) continue; /* too long for SDP_MAX */
        CHECK(sdp_build(&id, out, len - 1) == 0 && sdp_build(&id, out, len) == len);
        uint32_t at = 0, records = 0;
        while (at < len && out[at] != 0) {
            at += 1U + 2U * out[at] + 4U;
            const uint32_t size = 3U + (uint32_t)(out[at + 1] << 8 | out[at + 2]);
            CHECK(out[at] == 0x36 && at + size <= len && all_elements(&out[at], size));
            uint32_t previous = 0, i = at + 3, head; /* attribute IDs must rise */
            while (i < at + size) {
                const uint32_t attribute = (uint32_t)(out[i + 1] << 8 | out[i + 2]) + 1U;
                CHECK(out[i] == 9 && attribute > previous);
                previous = attribute;
                i += 3U;
                i += element(&out[i], at + size - i, &head);
            }
            at += size;
            records++;
        }
        CHECK((at == len - 1 || at == len - 2) && out[len - 1] == 0 && len % 2U == 0 && records == 2);
    }
}

int main(void) {
    test_setup();
    test_dead_radio();
    test_reports();
    test_report_kept();
    test_control();
    test_set_report();
    test_outputs();
    test_reconnect();
    test_rejected();
    test_sdp();
    return check_result();
}
