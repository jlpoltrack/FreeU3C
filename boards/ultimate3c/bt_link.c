#include "bt_link.h"

#include <stddef.h>

#include "bytes.h"
#include "hid_report.h"
#include "p10.h"
#include "sdp.h"

/* Commands. */
#define CMD_ADDRESS 0x00U
#define CMD_BLE_ADDRESS 0x01U
#define CMD_VISIBLE 0x02U
#define CMD_NAME 0x03U
#define CMD_BLE_NAME 0x04U
#define CMD_CONFIRM_MODE 0x0CU
#define CMD_DISCONNECT 0x11U
#define CMD_CLASS 0x15U
#define CMD_BLE_BONDS 0x26U
#define CMD_CONFIRM 0x28U
#define CMD_UNKNOWN_39 0x39U
#define CMD_UNKNOWN_42 0x42U
#define CMD_UNKNOWN_79 0x79U
#define CMD_SDP 0xA0U
#define CMD_REPORT 0xB0U
#define CMD_RECONNECT 0xB1U
#define CMD_CONTROL 0xB2U
/* Events. */
#define EVENT_LINK_DOWN 0x03U
#define EVENT_DONE 0x06U
#define EVENT_CONFIRM 0x0EU
#define EVENT_CONNECTED 0xB0U
#define EVENT_RECONNECT_FAILED 0xB1U
#define EVENT_HOST_DATA 0xB2U
#define EVENT_PAIRED 0xB5U
#define EVENT_DISCONNECTED 0xB6U
#define EVENT_SNIFF 0xB8U
#define EVENT_CONTROL_1 0xBCU
#define EVENT_CONTROL_2 0xBFU

#define NAME_SIZE 31U
#define BLE_NAME_SIZE 14U
#define BLE_BONDS_SIZE 170U
#define VISIBLE_BOTH 0x03U
#define CONFIRM_MS 500U    /* the stock app's limit too */
#define RECONNECT_MS 6000U /* give up on an attempt that got no answer */
#define RETRY_MS 300U
#define REJECTED_MS 2000U /* a host that is off or away takes longer than this */
#define REJECTED_MAX 3U
#define STUCK_MS 3000U
#define EVENTS_PER_TASK 8U
#define REPORT_MS_MAX 100U

/* Start-up commands in the stock app's order. Its Bluetooth LE services (76, 77, 78) are left out. */
static const uint8_t setup_steps[] = {CMD_BLE_NAME, CMD_BLE_ADDRESS, CMD_ADDRESS, CMD_CONFIRM_MODE, CMD_CLASS,
                                      CMD_SDP, CMD_NAME, CMD_BLE_BONDS, CMD_UNKNOWN_42, CMD_UNKNOWN_39,
                                      CMD_UNKNOWN_79, CMD_VISIBLE};
#define SETUP_STEPS ((uint32_t)sizeof(setup_steps))

static uint8_t scratch[SDP_MAX];

static bool usable_pairing(const uint8_t *pairing) {
    uint8_t all_or = 0;
    uint8_t all_and = 0xFF;
    for (uint32_t i = 6; i < 12U; i++) { /* the host address */
        all_or |= pairing[i];
        all_and &= pairing[i];
    }
    return all_or != 0U && all_and != 0xFFU;
}

bool bt_link_start(bt_link_t *l, const mode_config_t *c, volatile uint8_t *window, const uint8_t *pairing,
                   uint32_t now_ms) {
    if (!P10_ASSERT(l != NULL && c != NULL && window != NULL && c->link == LINK_BT)) return false;
    *l = (bt_link_t){.rx = {window, RADIO_RING_RX}, .tx = {window, RADIO_RING_TX}, .since_ms = now_ms, .drained_ms = now_ms};
    if (pairing != NULL && usable_pairing(pairing)) {
        copy_bytes(l->pairing, pairing, BT_PAIRING_SIZE);
        l->has_pairing = true;
    }
    return true;
}

/* For messages whose confirmation does not matter. */
static bool post(bt_link_t *l, uint8_t op, const uint8_t *data, uint32_t len) {
    const bool sent = radio_ring_send(&l->tx, op, data, (uint16_t)len);
    if (!sent) l->dropped++;
    return sent;
}

static void send(bt_link_t *l, uint8_t op, const uint8_t *data, uint32_t len, uint32_t now) {
    if (!post(l, op, data, len)) return; /* same as not confirmed */
    l->sent_ms = now;
    l->waiting = true;
    l->waiting_op = op;
}

/* Text padded with zeros. */
static void padded_name(const char *name, uint32_t size) {
    fill_bytes(scratch, 0, size);
    for (uint32_t i = 0; i < size && name[i] != '\0'; i++) scratch[i] = (uint8_t)name[i];
}

/* Puts the data of a start-up command in scratch and returns its length; 0 on error. */
static uint32_t setup_data(const mode_config_t *c, uint8_t op) {
    static const uint8_t gamepad_class[3] = {0x08, 0x25, 0x00}; /* peripheral, gamepad, limited discoverable */
    const mode_identity_t id = mode_identity(c->mode, LINK_BT);
    switch (op) {
        case CMD_BLE_NAME: padded_name("Gamepad", BLE_NAME_SIZE); return BLE_NAME_SIZE;
        case CMD_ADDRESS:
        case CMD_BLE_ADDRESS:
            for (uint32_t i = 0; i < 6U; i++) scratch[i] = c->address[5U - i];
            if (op == CMD_BLE_ADDRESS) scratch[0] ^= 0x80U; /* any address other than the Classic one */
            return 6;
        case CMD_CLASS: copy_bytes(scratch, gamepad_class, sizeof(gamepad_class)); return sizeof(gamepad_class);
        case CMD_SDP: return sdp_build(&id, scratch, sizeof(scratch));
        case CMD_NAME: padded_name(id.name, NAME_SIZE); return NAME_SIZE;
        case CMD_BLE_BONDS: fill_bytes(scratch, 0, BLE_BONDS_SIZE); return BLE_BONDS_SIZE;
        case CMD_CONFIRM_MODE: scratch[0] = 1; return 1;
        case CMD_UNKNOWN_42: scratch[0] = 2; return 1;
        case CMD_UNKNOWN_39: put_u16(scratch, 0x00C8); return 2;
        case CMD_UNKNOWN_79: put_u16(scratch, 0x0400); return 2;
        case CMD_VISIBLE: scratch[0] = 0; return 1;
        default: return 0;
    }
}

static void set_visible(bt_link_t *l, uint32_t now) {
    const uint8_t both = VISIBLE_BOTH;
    send(l, CMD_VISIBLE, &both, 1, now);
}

static void reconnect(bt_link_t *l, uint32_t now) {
    uint8_t data[24];
    copy_bytes(data, &l->pairing[6], 6);
    put_u16(&data[6], 0x12C0); /* probably the time limit in 0.625 ms units: 3 s */
    copy_bytes(&data[8], &l->pairing[12], 16);
    send(l, CMD_RECONNECT, data, sizeof(data), now);
    l->since_ms = now;
}

/* Reports to the host stop; next a stored host is called, else the pad waits to be found. So it does if that host keeps
 * rejecting it; its pairing stays until there is a new one. */
static void look_for_host(bt_link_t *l, uint32_t now) {
    l->state = l->has_pairing && l->rejected < REJECTED_MAX ? BT_RECONNECTING : BT_VISIBLE;
    l->since_ms = now;
    l->report_ms = 0;
    set_visible(l, now); /* also with a stored host, so that it can call us */
}

static void run_setup(bt_link_t *l, const mode_config_t *c, uint32_t now) {
    if (l->waiting) return;
    if (l->step >= SETUP_STEPS) {
        look_for_host(l, now);
        return;
    }
    const uint8_t op = setup_steps[l->step++];
    const uint32_t len = setup_data(c, op);
    if (len == 0U) {
        l->refused++;
        return;
    }
    send(l, op, scratch, len, now);
    if (!l->waiting) l->refused++;
}

static void reply(bt_link_t *l, const uint8_t *data, uint32_t len) {
    (void)post(l, CMD_CONTROL, data, len);
}

static void reply_byte(bt_link_t *l, uint8_t value) {
    reply(l, &value, 1);
}

/* What a host writes with SET_REPORT, "5x <id> ...". The bootloader only talks over USB, so it can't be started from here. */
static bool on_set_report(mode_config_t *c, const uint8_t *data, uint32_t len) {
    const uint32_t kind = data[0] & 0x03U;
    if (len < 2U) return false;
    if (kind == 2U) mode_output(c, &data[1], len - 1U);
    if (kind != 3U) return true;
    return data[1] != BOOT_REPORT_ID && mode_set_feature(c, &data[1], len - 1U);
}

/* What the host sends: "A2 <id> ..." on the interrupt channel, and SET_REPORT, which the radio core has answered itself by then. */
static void on_host_data(mode_config_t *c, const uint8_t *data, uint32_t len) {
    if (len < 2U) return;
    if (data[0] == 0xA2U) mode_output(c, &data[1], len - 1U);
    if ((data[0] >> 4) == 0x5U) (void)on_set_report(c, data, len); /* no way to refuse: the host reads back */
}

/* HID control channel. The first byte is the message type in the high half and a parameter in the low. */
static void on_control(bt_link_t *l, mode_config_t *c, const uint8_t *data, uint32_t len) {
    if (len == 0U) return;
    const uint32_t kind = data[0] & 0x03U; /* 1 input, 2 output, 3 feature */
    switch (data[0] >> 4) {
        case 0x1U: /* control */
            if (data[0] != 0x15U) break;
            l->has_pairing = false; /* the host unplugged the virtual cable: forget it */
            l->pairing_changed = true;
            break;
        case 0x4U: { /* get report */
            const uint32_t got = kind == 3U && len >= 2U ? mode_get_feature(c, data[1], &scratch[1], 64U) : 0U;
            scratch[0] = 0xA3;
            if (got > 0U) reply(l, scratch, got + 1U);
            else reply_byte(l, 0x02); /* no such report */
            break;
        }
        case 0x5U: /* set report: not seen here so far, see on_host_data */
            reply_byte(l, on_set_report(c, data, len) ? 0x00U : 0x04U);
            break;
        case 0x6U: { /* get protocol: always the report protocol */
            const uint8_t answer[2] = {0xA0, 0x01};
            reply(l, answer, sizeof(answer));
            break;
        }
        case 0x7U: /* set protocol */
        case 0x9U: /* set idle */
            reply_byte(l, 0x00);
            break;
        case 0x0U: break;               /* handshake: no answer */
        default: reply_byte(l, 0x03); break; /* not supported */
    }
}

static void on_connected(bt_link_t *l, const mode_config_t *c, uint32_t now) {
    if (l->state == BT_CONNECTED || !mode_start(c->mode, LINK_BT)) return;
    l->state = BT_CONNECTED;
    l->unsent = false;
    l->since_ms = now;
    l->waiting = false;
    l->report_ms = 0;
}

static void on_call_failed(bt_link_t *l, uint32_t now) {
    if (now - l->since_ms < REJECTED_MS) l->rejected++;
    l->waiting = false;
    l->since_ms = now - RECONNECT_MS + RETRY_MS;
    if (l->rejected >= REJECTED_MAX) look_for_host(l, now);
}

static void on_disconnected(bt_link_t *l, uint32_t now) {
    if (l->state == BT_CONNECTED) {
        l->rejected = now - l->since_ms < REJECTED_MS ? (uint8_t)(l->rejected + 1U) : 0U;
        look_for_host(l, now);
    } else if (l->state == BT_RECONNECTING && l->waiting_op == CMD_RECONNECT) {
        on_call_failed(l, now);
    } else if (l->state == BT_VISIBLE) {
        set_visible(l, now); /* a try to pair failed: the link may have hidden us */
    }
}

static void on_event(bt_link_t *l, mode_config_t *c, const radio_packet_t *p, uint32_t now) {
    switch (p->code) {
        case EVENT_DONE:
            if (p->len < 2U || !l->waiting || p->data[0] != l->waiting_op) break;
            l->waiting = false;
            if (p->data[1] != 0U && l->state == BT_SETUP) l->refused++;
            break;
        case EVENT_CONFIRM: { /* accept the pairing: there is no screen to compare numbers on */
            const uint8_t accept = 0;
            (void)post(l, CMD_CONFIRM, &accept, 1);
            break;
        }
        case EVENT_PAIRED:
            if (p->len != BT_PAIRING_SIZE) break;
            copy_bytes(l->pairing, p->data, BT_PAIRING_SIZE);
            l->has_pairing = usable_pairing(l->pairing);
            l->pairing_changed = true;
            l->rejected = 0;
            break;
        case EVENT_CONNECTED: on_connected(l, c, now); break;
        case EVENT_RECONNECT_FAILED:
            if (l->state == BT_RECONNECTING) on_call_failed(l, now);
            break;
        case EVENT_LINK_DOWN: /* perhaps never sent for HID links; the stock app acts on it too */
        case EVENT_DISCONNECTED:
            mode_reset_effects(c);
            on_disconnected(l, now);
            break;
        case EVENT_SNIFF:
            if (p->len < 2U) break;
            l->report_ms = get_u16le(p->data) * 5U / 8U; /* units of 0.625 ms */
            if (l->report_ms > REPORT_MS_MAX) l->report_ms = REPORT_MS_MAX;
            break;
        case EVENT_HOST_DATA: on_host_data(c, p->data, p->len); break;
        case EVENT_CONTROL_1:
        case EVENT_CONTROL_2: on_control(l, c, p->data, p->len); break;
        default: break;
    }
}

static void send_report(bt_link_t *l, const mode_config_t *c, const pad_state_t *s) {
    static pad_report_t report;
    if (l->drained_ms != s->ms || s->ms - l->sent_ms < l->report_ms) return;
    if (!l->unsent && !mode_next_report(c, s, &report)) return; /* one that couldn't be posted goes first: its change isn't told again */
    scratch[0] = 0xA1;
    copy_bytes(&scratch[1], report.data, report.len);
    l->unsent = !post(l, CMD_REPORT, scratch, report.len + 1U);
    if (!l->unsent) l->sent_ms = s->ms;
}

void bt_link_task(bt_link_t *l, mode_config_t *c, const pad_state_t *s) {
    static radio_packet_t packet;
    if (!P10_ASSERT(l != NULL && c != NULL && s != NULL) || l->state == BT_FAILED) return;
    const uint32_t now = s->ms;
    for (uint32_t i = 0; i < EVENTS_PER_TASK; i++) {
        const radio_rx_result_t r = radio_ring_receive(&l->rx, &packet);
        if (r == RADIO_RX_PACKET) on_event(l, c, &packet, now);
        if (r == RADIO_RX_BAD) l->state = BT_FAILED;
        if (r == RADIO_RX_BAD || r == RADIO_RX_EMPTY) break;
    }
    if (radio_ring_drained(&l->tx)) l->drained_ms = now;
    if (now - l->drained_ms > STUCK_MS) l->state = BT_FAILED;
    if (l->waiting && now - l->sent_ms > CONFIRM_MS) {
        l->waiting = false;
        if (l->state == BT_SETUP) l->refused++;
    }
    switch (l->state) {
        case BT_SETUP: run_setup(l, c, now); break;
        case BT_RECONNECTING:
            if (!l->has_pairing) look_for_host(l, now);
            else if (!l->waiting && (l->waiting_op != CMD_RECONNECT || now - l->since_ms >= RECONNECT_MS)) reconnect(l, now);
            break;
        case BT_CONNECTED: send_report(l, c, s); break;
        case BT_VISIBLE:
        case BT_FAILED:
        default: break;
    }
}

void bt_link_stop(bt_link_t *l) {
    const uint8_t hidden = 0;
    if (!P10_ASSERT(l != NULL && l->tx.window != NULL)) return;
    (void)post(l, CMD_VISIBLE, &hidden, 1);
    (void)post(l, CMD_DISCONNECT, NULL, 0);
}
