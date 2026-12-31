/* The pad as a Bluetooth LE device with one host at a time. The library calls back only from within ble_radio_task, so
 * nothing here runs in an interrupt. */
#include "le_link.h"

#include <stddef.h>

#include <CH58xBLE_LIB.h>

#include "ble_gatt.h"
#include "ble_pairing.h"
#include "ble_radio.h"
#include "bytes.h"
#include "p10.h"
#include "soc.h"

#define ANSWER_LIMIT_MS 3000U  /* the library has this long for each step */
#define SECURE_LIMIT_MS 30000U /* a host has this long to pair, or to show that it is the known one */
#define DROP_LIMIT_MS 35000U   /* a link to a host that is gone ends by itself after at most 32 s */
#define STOP_LIMIT_MS 60U
#define SETTLE_MS 2000U /* then ask for a shorter interval, once the host has read everything */
#define ADVERTISE_INTERVAL 32U /* in 0.625 ms: 20 ms, the shortest allowed. The pad only does it for a minute */
#define INTERVAL_MIN 6U /* in 1.25 ms: 7.5 ms, the shortest there is */
#define INTERVAL_MAX 9U /* 11.25 ms, which Apple allows for HID */
#define LINK_LOST 300U  /* in 10 ms */
#define APPEARANCE_GAMEPAD 0x03C4U
#define SCAN_NAME_MAX 29U

typedef struct {
    bool wanted, started, prepared, failed;
    bool dead; /* Bluetooth failed again after a restart: the pad goes on without it */
    bool new_host, paired; /* visible to all; there is a pairing to come back to */
    uint8_t address[6]; /* most significant byte first, without the serial */
    uint8_t task;
    uint8_t role; /* GAPROLE_... */
    bool asked, stopping; /* advertising was asked for and has not ended; it is to end */
    uint32_t step_ms; /* since when the library has owed an answer */
    bool linked, secure, drop, dropping, tuned;
    uint16_t link, interval; /* in 1.25 ms */
    uint32_t link_ms, secure_ms, sent_ms;
    bool sending, pending;
    pad_report_t report; /* waits for room if pending */
} ble_t;

static ble_t b;

static bool set_role(uint16_t what, const void *data, uint32_t len) {
    return GAPRole_SetParameter(what, (uint16_t)len, (void *)(uintptr_t)data) == SUCCESS;
}

static bool set_bond(uint16_t what, uint8_t data) {
    return GAPBondMgr_SetParameter(what, 1, &data) == SUCCESS;
}

static bool advertise(bool on) {
    const uint8_t enabled = on ? 1U : 0U;
    return set_role(GAPROLE_ADVERT_ENABLED, &enabled, 1);
}

static void on_role(gapRole_States_t state, gapRoleEvent_t *event) {
    const uint8_t opcode = event != NULL ? event->gap.opcode : 0U;
    b.role = (uint8_t)(state & GAPROLE_STATE_ADV_MASK);
    if (event != NULL && opcode == GAP_LINK_ESTABLISHED_EVENT && b.role == GAPROLE_CONNECTED) {
        b.linked = true;
        b.link = event->linkCmpl.connectionHandle;
        b.interval = event->linkCmpl.connInterval;
        b.link_ms = soc_millis();
        b.asked = false;
        ble_gatt_reset();
    }
    if (opcode == GAP_LINK_TERMINATED_EVENT || b.role == GAPROLE_WAITING) {
        b.linked = false;
        b.asked = false;
        b.stopping = false;
    }
    if (!b.linked) {
        b.secure = false;
        b.drop = false;
        b.dropping = false;
        b.tuned = false;
        b.sending = false;
        b.pending = false;
    }
}

static void on_interval(uint16_t link, uint16_t interval, uint16_t latency, uint16_t timeout) {
    (void)latency;
    (void)timeout;
    if (b.linked && link == b.link) b.interval = interval;
}

/* COMPLETE: a new pairing. BONDED: the known host proved itself with the stored key. */
static void on_pairing(uint16_t link, uint8_t state, uint8_t status) {
    if (!b.linked || link != b.link || state == GAPBOND_PAIRING_STATE_STARTED) return;
    if (status != SUCCESS) {
        if (state != GAPBOND_PAIRING_STATE_BOND_SAVED) b.drop = true;
        return;
    }
    if (state != GAPBOND_PAIRING_STATE_COMPLETE && state != GAPBOND_PAIRING_STATE_BONDED) return;
    if (!b.secure) b.secure_ms = soc_millis();
    b.secure = true;
    b.new_host = false;
    b.paired = true;
    ble_gatt_restore(link);
}

/* Messages to our task are answers to requests of ours; the callbacks tell all that matters. */
static uint16_t on_event(uint8_t task, uint16_t events) {
    if ((events & SYS_EVENT_MSG) == 0U) return 0;
    uint8_t *message = tmos_msg_receive(task);
    if (message == NULL) return 0;
    const bStatus_t status = tmos_msg_deallocate(message);
    (void)status; /* there is nothing else to do with it */
    return events & (uint16_t)~SYS_EVENT_MSG; /* what is left to do */
}

/* The address that hosts see, of the "static random" kind: it needs no registered maker's number. */
static void own_address(uint8_t out[6]) {
    for (uint32_t i = 0; i < 6U; i++) out[i] = b.address[5U - i];
    out[5] |= 0xC0U;
    out[4] ^= ble_pairing_serial(); /* a host must not take the pad for the one it knew after it was paired elsewhere */
}

static bool start_library(mode_config_t *c) {
    static gapBondCBs_t bond_callbacks = {NULL, on_pairing, NULL};
    static gapRolesCBs_t role_callbacks = {on_role, NULL, on_interval};
    uint8_t address[6];
    own_address(address);
    if (!ble_radio_start(address) || GAPRole_PeripheralInit() != SUCCESS) return false;
    b.task = TMOS_ProcessEventRegister(on_event);
    if (GAP_SetParamValue(TGAP_DISC_ADV_INT_MIN, ADVERTISE_INTERVAL) != SUCCESS ||
        GAP_SetParamValue(TGAP_DISC_ADV_INT_MAX, ADVERTISE_INTERVAL) != SUCCESS || !advertise(false)) {
        return false;
    }
    if (!set_bond(GAPBOND_PERI_BONDING_ENABLED, 1) || !set_bond(GAPBOND_PERI_MITM_PROTECTION, 0) ||
        !set_bond(GAPBOND_PERI_IO_CAPABILITIES, GAPBOND_IO_CAP_NO_INPUT_NO_OUTPUT) ||
        /* No GAPBOND_PERI_SC_PROTECTION: the library refuses it without elliptic-curve functions, which we don't have */
        !set_bond(GAPBOND_PERI_KEY_DIST_LIST, GAPBOND_KEYDIST_SENCKEY | GAPBOND_KEYDIST_MIDKEY)) {
        return false;
    }
    if (GGS_AddService(GATT_ALL_SERVICES) != SUCCESS || GATTServApp_AddService(GATT_ALL_SERVICES) != SUCCESS) return false;
    return ble_gatt_start(c) && GAPRole_PeripheralStartDevice(b.task, &bond_callbacks, &role_callbacks) == SUCCESS;
}

static bool set_names(const char *name) {
    uint8_t shown[2U + SCAN_NAME_MAX] = {0}, kept[GAP_DEVICE_NAME_LEN] = {0};
    uint8_t len = 0;
    while (len < SCAN_NAME_MAX && name[len] != '\0') {
        shown[2U + len] = (uint8_t)name[len];
        if (len < GAP_DEVICE_NAME_LEN - 1U) kept[len] = (uint8_t)name[len];
        len++;
    }
    shown[0] = len + 1U;
    shown[1] = GAP_ADTYPE_LOCAL_NAME_COMPLETE;
    uint16_t appearance = APPEARANCE_GAMEPAD;
    return set_role(GAPROLE_SCAN_RSP_DATA, shown, 2U + (uint32_t)len) &&
           GGS_SetParameter(GGS_DEVICE_NAME_ATT, sizeof(kept), kept) == SUCCESS &&
           GGS_SetParameter(GGS_APPEARANCE_ATT, sizeof(appearance), &appearance) == SUCCESS;
}

/* After le_link_start, once there is no link: shows the library the pairing, and the world the address and name. */
static bool prepare(const mode_config_t *c) {
    uint8_t address[6];
    own_address(address);
    return ble_pairing_show() && GAP_ConfigDeviceAddr(ADDRTYPE_STATIC, address) == SUCCESS &&
           set_names(mode_identity(c->mode, c->link).name);
}

/* A known pad does not show up in searches, and takes no new pairing: that needs the Pair button, as on the stock pad. */
static bool start_advertising(void) {
    const uint8_t flags = GAP_ADTYPE_FLAGS_BREDR_NOT_SUPPORTED | (b.new_host ? GAP_ADTYPE_FLAGS_GENERAL : 0U);
    const uint8_t data[11] = {2, GAP_ADTYPE_FLAGS, flags, 3, GAP_ADTYPE_APPEARANCE, APPEARANCE_GAMEPAD & 0xFFU,
                              APPEARANCE_GAMEPAD >> 8, 3, GAP_ADTYPE_16BIT_MORE, 0x12, 0x18}; /* HID service */
    const uint8_t mode = b.new_host ? GAPBOND_PAIRING_MODE_WAIT_FOR_REQ : GAPBOND_PAIRING_MODE_NO_PAIRING;
    b.asked = true;
    return set_bond(GAPBOND_PERI_PAIRING_MODE, mode) && set_role(GAPROLE_ADVERT_DATA, data, sizeof(data)) && advertise(true);
}

bool le_link_start(const mode_config_t *c, const uint8_t *pairing, uint32_t now_ms) {
    if (!P10_ASSERT(c != NULL && c->mode < MODE_COUNT && c->link == LINK_LE) || b.failed) return false;
    if (b.dead) return true;
    const bool known = ble_pairing_load(pairing);
    if (!known) ble_pairing_set_serial((uint8_t)ble_radio_random());
    copy_bytes(b.address, c->address, sizeof(b.address));
    b.wanted = true;
    b.prepared = false;
    b.new_host = !known;
    b.paired = known;
    b.step_ms = now_ms;
    return true;
}

static void fail(void) {
    b.failed = ble_radio_give_up();
    b.dead = !b.failed;
}

static bool late(uint32_t now) {
    return now - b.step_ms > ANSWER_LIMIT_MS && now >= b.step_ms;
}

static void end_link(void) {
    if (b.dropping) return;
    b.dropping = GAPRole_TerminateLink(b.link) == SUCCESS;
}

/* Without a link: from the library's start to advertising. */
static void run_alone(const mode_config_t *c, uint32_t now) {
    const bool idle = b.role == GAPROLE_STARTED || b.role == GAPROLE_WAITING;
    if (b.role == GAPROLE_ERROR || late(now)) {
        fail();
    } else if (b.role == GAPROLE_ADVERTISING && b.prepared) {
        b.step_ms = now;
    } else if (b.role == GAPROLE_ADVERTISING && !b.stopping) { /* for the last pairing: starts again once it has stopped */
        b.stopping = true;
        b.step_ms = now;
        if (!advertise(false)) fail();
    } else if (idle && (!b.prepared || !b.asked)) {
        const bool ready = b.prepared || prepare(c);
        b.prepared = ready;
        if (!ready || !start_advertising()) fail();
        b.step_ms = now;
    }
}

/* No faster than the link takes reports, or old ones would queue up. */
static void send(const mode_config_t *c, const pad_state_t *s) {
    const uint32_t spacing = (uint32_t)b.interval * 5U / 4U + 1U;
    if (!ble_gatt_listening()) return;
    if (!b.sending) {
        b.sending = mode_start(c->mode, c->link);
        b.sent_ms = s->ms - spacing;
    }
    if (!b.pending) {
        if (s->ms - b.sent_ms < spacing || !mode_next_report(c, s, &b.report)) return;
        b.sent_ms = s->ms;
    }
    b.pending = !ble_gatt_send(b.link, &b.report);
}

static void run_link(const mode_config_t *c, const pad_state_t *s, uint32_t now) {
    if (!b.dropping) b.step_ms = now;
    if (now - b.step_ms > DROP_LIMIT_MS && now >= b.step_ms) fail();
    if (!b.prepared || b.drop || (!b.secure && now - b.link_ms > SECURE_LIMIT_MS && now >= b.link_ms)) {
        end_link();
        return;
    }
    if (!b.secure) return;
    if (!b.tuned && now - b.secure_ms >= SETTLE_MS && now >= b.secure_ms) {
        b.tuned = true;
        /* The host decides. If it refuses, the pad goes on with what it has. */
        const bStatus_t status = b.interval <= INTERVAL_MAX ? (bStatus_t)SUCCESS
                                                            : GAPRole_PeripheralConnParamUpdateReq(b.link, INTERVAL_MIN, INTERVAL_MAX,
                                                                                                   0, LINK_LOST, b.task);
        (void)status;
    }
    ble_gatt_battery(b.link, s->battery_percent);
    send(c, s);
}

void le_link_task(mode_config_t *c, const pad_state_t *s) {
    if (!P10_ASSERT(c != NULL && s != NULL) || !b.wanted || b.failed || b.dead) return;
    const uint32_t now = soc_millis();
    if (!b.started) {
        b.started = true;
        b.role = GAPROLE_INIT;
        if (!start_library(c)) fail();
        b.step_ms = soc_millis();
        return;
    }
    ble_radio_task(now);
    if (b.linked) run_link(c, s, now);
    else run_alone(c, now);
}

void le_link_stop(void) {
    b.wanted = false;
    if (!b.started || b.failed || b.dead) return;
    if (!advertise(false)) fail();
    if (b.linked) end_link();
    for (uint32_t i = 0; i < STOP_LIMIT_MS && !b.failed && !b.dead && (b.linked || b.role == GAPROLE_ADVERTISING); i++) {
        soc_delay_ms(1);
        ble_radio_task(soc_millis());
    }
}

/* The library's interrupts go on, and a host may still be on its way in or out. */
void le_link_idle(void) {
    if (b.wanted || !b.started || b.failed || b.dead) return;
    ble_radio_task(soc_millis());
    if (b.linked) end_link();
}

bt_state_t le_link_state(void) {
    if (b.failed) return BT_FAILED;
    if (b.linked && b.secure) return BT_CONNECTED;
    if (!b.started || !b.prepared || b.dead) return BT_SETUP;
    return b.new_host ? BT_VISIBLE : BT_RECONNECTING;
}

bool le_link_take_pairing(uint8_t *out) {
    return b.linked && b.secure && ble_pairing_take(out);
}
