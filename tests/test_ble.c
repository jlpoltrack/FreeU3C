/* The 3C+'s Bluetooth LE above WCH's library, against a small stand-in for the library: a host that pairs, listens,
 * leaves and comes back. */
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <CH58xBLE_LIB.h>

#include "ble_pairing.h"
#include "ble_radio.h"
#include "le_link.h"
#include "check.h"
#include "hid_map.h"
#include "hid_report.h"
#include "pad_config.h"
#include "soc.h"

bStatus_t tmos_snv_write(tmosSnvId_t id, tmosSnvLen_t len, void *data);

#define LINK 3U
#define HOST_ITEM 0x200U
#define KEY_ITEM 0x201U
#define IRK_ITEM 0x203U

static mode_config_t c;
static pad_state_t s;
static uint32_t now, rng = 0x1234567;

/* ---- the library */
static gapRolesCBs_t *roles;
static gapBondCBs_t *bonds;
static struct {
    gattAttribute_t *a;
    unsigned n;
    gattServiceCBs_t *cb;
} service[4];
static unsigned services, notes, sent_len, params_asked, radio_starts;
static uint8_t sent[64], adv_on, adv_data[31], scan[31], address[6], pairing_mode, seen_host[16];
static uint16_t sent_handle;
static bool busy, advertising, library_dead, gave_up, failed_before, ending, host_seen;
static gapRole_States_t role;

bool ble_radio_start(const uint8_t a[6]) {
    (void)a;
    radio_starts++;
    return !library_dead;
}
uint32_t ble_radio_random(void) { return rng++; }
bool ble_radio_give_up(void) {
    gave_up = true;
    return !failed_before;
}
uint32_t soc_millis(void) { return now; }
void soc_delay_ms(uint32_t ms) { now += ms; }

static void tell(gapRole_States_t state, uint8_t opcode) {
    gapRoleEvent_t e = {0};
    e.linkCmpl.opcode = opcode;
    if (opcode == GAP_LINK_ESTABLISHED_EVENT) {
        e.linkCmpl.connectionHandle = LINK;
        e.linkCmpl.connInterval = 24;
    }
    role = state;
    roles->pfnStateChange(state, &e);
}
void ble_radio_task(uint32_t t) {
    (void)t;
    if (roles == NULL || library_dead) return;
    if (ending) { /* the library tells of it later, not from within the call */
        ending = false;
        tell(GAPROLE_WAITING, GAP_LINK_TERMINATED_EVENT);
        return;
    }
    if (role == GAPROLE_INIT) {
        tell(GAPROLE_STARTED, GAP_DEVICE_INIT_DONE_EVENT);
    } else if (adv_on && !advertising && role != GAPROLE_CONNECTED) {
        advertising = true;
        tell(GAPROLE_ADVERTISING, GAP_MAKE_DISCOVERABLE_DONE_EVENT);
    } else if (!adv_on && advertising) {
        advertising = false;
        tell(GAPROLE_WAITING, GAP_END_DISCOVERABLE_DONE_EVENT);
    }
}
bStatus_t GAPRole_PeripheralInit(void) { return SUCCESS; }
tmosTaskID TMOS_ProcessEventRegister(pTaskEventHandlerFn f) { (void)f; return 7; }
uint8_t *tmos_msg_receive(tmosTaskID t) { (void)t; return NULL; }
bStatus_t tmos_msg_deallocate(uint8_t *m) { (void)m; return SUCCESS; }
bStatus_t GAP_SetParamValue(uint16_t id, uint16_t v) { (void)id; (void)v; return SUCCESS; }
bStatus_t GAPRole_SetParameter(uint16_t id, uint16_t len, void *v) {
    if (id == GAPROLE_ADVERT_ENABLED) adv_on = *(uint8_t *)v;
    if (id == GAPROLE_ADVERT_DATA) memcpy(adv_data, v, len);
    if (id == GAPROLE_SCAN_RSP_DATA) memcpy(scan, v, len);
    return len <= 31 ? SUCCESS : INVALIDPARAMETER;
}
bStatus_t GAPBondMgr_SetParameter(uint16_t id, uint8_t len, void *v) {
    (void)len;
    uint8_t blank[28];
    memset(blank, 0xFF, sizeof blank);
    if (id == GAPBOND_PERI_SC_PROTECTION && *(uint8_t *)v != 0) return bleNoResources; /* as the library, without GAPBondMgr_EccInit */
    if (id == GAPBOND_PERI_PAIRING_MODE) pairing_mode = *(uint8_t *)v;
    if (id == GAPBOND_ERASE_ALLBONDS) {
        CHECK(role != GAPROLE_CONNECTED); /* the library puts it off during a link */
        CHECK(tmos_snv_write(HOST_ITEM, 16, blank) == SUCCESS && tmos_snv_write(KEY_ITEM, 28, blank) == SUCCESS);
        host_seen = tmos_snv_read(HOST_ITEM, 16, seen_host) == SUCCESS;
    }
    return SUCCESS;
}
bStatus_t GGS_AddService(uint32_t x) { (void)x; return SUCCESS; }
bStatus_t GATTServApp_AddService(uint32_t x) { (void)x; return SUCCESS; }
bStatus_t GGS_SetParameter(uint8_t id, uint8_t len, void *v) { (void)id; (void)v; return len <= GAP_DEVICE_NAME_LEN ? SUCCESS : INVALIDPARAMETER; }
bStatus_t GAPRole_PeripheralStartDevice(uint8_t t, gapBondCBs_t *b, gapRolesCBs_t *r) {
    (void)t;
    bonds = b;
    roles = r;
    return SUCCESS;
}
/* cppcheck-suppress constParameterPointer ; the library sets the type */
bStatus_t GAP_ConfigDeviceAddr(uint8_t type, uint8_t *a) {
    CHECK(type == ADDRTYPE_STATIC && !advertising && role != GAPROLE_CONNECTED);
    memcpy(address, a, 6);
    return SUCCESS;
}
bStatus_t GAPRole_TerminateLink(uint16_t link) {
    CHECK(link == LINK && role == GAPROLE_CONNECTED && !ending);
    ending = true;
    return SUCCESS;
}
bStatus_t GAPRole_PeripheralConnParamUpdateReq(uint16_t l, uint16_t a, uint16_t b, uint16_t lat, uint16_t t, uint8_t task) {
    CHECK(l == LINK && a == 6 && b == 9 && lat == 0 && t == 300 && task == 7);
    params_asked++;
    roles->pfnParamUpdate(l, 9, lat, t);
    return SUCCESS;
}
bStatus_t GATTServApp_RegisterService(gattAttribute_t *a, uint16_t n, uint8_t key, gattServiceCBs_t *cb) {
    static uint16_t handle = 20;
    if (services >= 4) return FAILURE;
    CHECK(key == 16 && a[0].type.uuid[0] == 0x00 && a[0].type.uuid[1] == 0x28);
    service[services].a = a;
    service[services].n = n;
    service[services++].cb = cb;
    for (unsigned i = 0; i < n; i++) a[i].handle = handle++;
    return SUCCESS;
}
void GATTServApp_InitCharCfg(uint16_t link, gattCharCfg_t *t) {
    CHECK(link == INVALID_CONNHANDLE);
    for (int i = 0; i < 2; i++) t[i] = (gattCharCfg_t){INVALID_CONNHANDLE, 0};
}
uint16_t GATTServApp_ReadCharCfg(uint16_t link, gattCharCfg_t *t) { return t[0].connHandle == link ? t[0].value : 0; }
/* cppcheck-suppress constParameterPointer ; the library sets the type */
bStatus_t GATTServApp_ProcessCCCWriteReq(uint16_t link, gattAttribute_t *a, uint8_t *v, uint16_t len, uint16_t off, uint16_t ok) {
    CHECK(len == 2 && off == 0 && ok == 1);
    ((gattCharCfg_t *)(void *)a->pValue)[0] = (gattCharCfg_t){link, v[0]};
    return SUCCESS;
}
void *GATT_bm_alloc(uint16_t l, uint8_t op, uint16_t size, uint16_t *got, uint8_t flag) {
    static uint8_t room[64];
    (void)got;
    (void)flag;
    CHECK(l == LINK && op == ATT_HANDLE_VALUE_NOTI && size <= sizeof room);
    return busy ? NULL : room;
}
void GATT_bm_free(gattMsg_t *m, uint8_t op) { (void)m; (void)op; }
/* cppcheck-suppress constParameterPointer ; the library sets the type */
bStatus_t GATT_Notification(uint16_t l, attHandleValueNoti_t *n, uint8_t auth) {
    CHECK(l == LINK && !auth);
    memcpy(sent, n->pValue, n->len);
    sent_len = n->len;
    sent_handle = n->handle;
    notes++;
    return SUCCESS;
}

/* ---- the host */
static void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i++) {
        s.ms = ++now;
        le_link_task(&c, &s);
    }
}
static void link_up(void) {
    CHECK(advertising);
    advertising = false;
    adv_on = 0;
    tell(GAPROLE_CONNECTED, GAP_LINK_ESTABLISHED_EVENT);
}
static gattAttribute_t *attribute(uint16_t uuid, unsigned skip, gattServiceCBs_t **cb) {
    for (unsigned k = 0; k < services; k++) {
        for (unsigned i = 0; i < service[k].n; i++) {
            gattAttribute_t *a = &service[k].a[i];
            if ((a->type.uuid[0] | a->type.uuid[1] << 8) != uuid || skip-- != 0) continue;
            *cb = service[k].cb;
            return a;
        }
    }
    return NULL;
}
static int get(uint16_t uuid, unsigned skip, uint8_t *out, uint16_t offset, uint16_t max) {
    gattServiceCBs_t *cb = NULL;
    gattAttribute_t *a = attribute(uuid, skip, &cb);
    uint16_t len = 0;
    if (a == NULL) return -1000;
    const uint8_t status = cb->pfnReadAttrCB(LINK, a, out, &len, offset, max, 0);
    return status == SUCCESS ? len : -(int)status;
}
static int put(uint16_t uuid, unsigned skip, const uint8_t *data, uint16_t len) {
    gattServiceCBs_t *cb = NULL;
    gattAttribute_t *a = attribute(uuid, skip, &cb);
    uint8_t copy[80];
    if (a == NULL) return -1000;
    memcpy(copy, data, len);
    return -(int)cb->pfnWriteAttrCB(LINK, a, copy, len, 0, 0);
}
static void pair_with(uint8_t mark) {
    uint8_t host[16] = {mark, 2, 3, 4, 5, 6, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 1, 0, 0, 1}, key[28], irk[16];
    memset(key, mark, sizeof key);
    key[26] = 16;
    memset(irk, mark + 1, sizeof irk);
    CHECK(tmos_snv_write(HOST_ITEM, 16, host) == SUCCESS && tmos_snv_write(KEY_ITEM, 28, key) == SUCCESS);
    CHECK(tmos_snv_write(IRK_ITEM, 16, irk) == SUCCESS && tmos_snv_write(0x7000, 48, key) == SUCCESS);
    bonds->pairStateCB(LINK, GAPBOND_PAIRING_STATE_STARTED, SUCCESS);
    bonds->pairStateCB(LINK, GAPBOND_PAIRING_STATE_COMPLETE, SUCCESS);
}

static void test_map(void) {
    hid_report_t r[8];
    CHECK(hid_map_reports(hid_report_descriptor_analog, HID_DESCRIPTOR_SIZE_ANALOG, r, 8) == 5);
    CHECK(r[0].id == 1 && r[0].kind == HID_INPUT && r[0].bytes == HID_REPORT_SIZE_ANALOG - 1);
    CHECK(r[1].kind == HID_FEATURE && r[1].bytes == SETTINGS_REPORT_SIZE - 1);
    CHECK(hid_map_reports(hid_report_descriptor_analog, HID_DESCRIPTOR_SIZE_ANALOG, r, 4) == 0);
    CHECK(hid_map_reports(hid_report_descriptor_analog, HID_DESCRIPTOR_SIZE_ANALOG - 40, r, 8) != 5);
    CHECK(hid_map_reports((const uint8_t[]){0x75, 8, 0x95, 1, 0x81, 2}, 6, r, 8) == 0);          /* no ID */
    CHECK(hid_map_reports((const uint8_t[]){0x85, 1, 0x75, 4, 0x95, 1, 0x81, 2}, 8, r, 8) == 0); /* half a byte */
    CHECK(hid_map_reports((const uint8_t[]){0x85, 1, 0x75}, 3, r, 8) == 0);
    CHECK(hid_map_reports((const uint8_t[]){0xFE, 1, 0x75}, 3, r, 8) == 0);
}

static uint8_t record[BT_PAIRING_SIZE];

static void test_new_host(void) {
    CHECK(le_link_start(&c, record, now) && le_link_state() == BT_SETUP); /* nothing saved: a blank record */
    run(20);
    CHECK(le_link_state() == BT_VISIBLE && advertising && pairing_mode == GAPBOND_PAIRING_MODE_WAIT_FOR_REQ && !host_seen);
    CHECK(adv_data[2] == 6 && adv_data[5] == 0xC4 && adv_data[9] == 0x12 && adv_data[10] == 0x18);
    CHECK((address[5] & 0xC0) == 0xC0 && address[0] == 3 && address[3] == 0xD8);
    CHECK(scan[0] == strlen(PAD_NAME) + 1 && memcmp(&scan[2], PAD_NAME, strlen(PAD_NAME)) == 0);
    link_up();
    run(10);
    CHECK(le_link_state() == BT_VISIBLE && !le_link_take_pairing(record));
    pair_with(0x40);
    run(100);
    CHECK(le_link_state() == BT_CONNECTED && notes == 0); /* the host does not listen yet */
    CHECK(le_link_take_pairing(record) && record[2] == 0x40 && !le_link_take_pairing(record));
}

static void test_services(void) {
    uint8_t d[80];
    CHECK(get(0x2A50, 0, d, 0, 64) == 7 && d[0] == 2 && d[1] == 0x09 && d[2] == 0x12 && d[3] == 1);
    CHECK(get(0x2A4B, 0, d, 0, 64) == 64 && memcmp(d, hid_report_descriptor_analog, 64) == 0);
    CHECK(get(0x2A4B, 0, d, 128, 64) == HID_DESCRIPTOR_SIZE_ANALOG - 128 && get(0x2A4B, 0, d, 200, 64) == -ATT_ERR_INVALID_OFFSET);
    CHECK(get(0x2A4A, 0, d, 0, 64) == 4 && d[0] == 0x11 && d[1] == 1);
    CHECK(get(0x2908, 0, d, 0, 64) == 2 && d[0] == 1 && d[1] == 1);
    CHECK(get(0x2908, 1, d, 0, 64) == 2 && d[0] == SETTINGS_REPORT_ID && d[1] == 3);
    CHECK(get(0x2A4D, 1, d, 0, 64) == SETTINGS_REPORT_SIZE - 1);
    CHECK(get(0x2A4D, 4, d, 0, 22) == 22 && get(0x2A4D, 4, d, 44, 22) == LIVE_SIZE - 44); /* a long one in parts */
    d[0] = 'B'; d[1] = 'O'; d[2] = 'O'; d[3] = 'X'; d[4] = d[5] = d[6] = 0;
    CHECK(put(0x2A4D, 2, d, 7) == -ATT_ERR_INVALID_VALUE && !c.effects.enter_bootloader);
    CHECK(put(0x2A4D, 0, d, 7) == -ATT_ERR_WRITE_NOT_PERMITTED && put(0x2A50, 0, d, 7) == -ATT_ERR_WRITE_NOT_PERMITTED);
    CHECK(put(0x2A4C, 0, d, 1) == 0);
    for (unsigned k = 0; k < services; k++) /* all but the names and the battery needs encryption */
        for (unsigned i = 0; i < service[k].n; i++)
            if (service[k].a[i].type.uuid[1] == 0x2A && service[k].a[i].type.uuid[0] > 0x40 && service[k].a[i].type.uuid[0] < 0x50)
                CHECK((service[k].a[i].permissions & 0x3F) == 0 && service[k].a[i].permissions != 0);
}

static void test_reports(void) {
    CHECK(put(0x2902, 1, (const uint8_t[]){1, 0}, 2) == 0 && le_link_take_pairing(record)); /* first is the battery's */
    notes = 0;
    run(2);
    gattServiceCBs_t *cb = NULL;
    const uint16_t input = attribute(0x2A4D, 0, &cb)->handle;
    CHECK(notes == 1 && sent_len == HID_REPORT_SIZE_ANALOG - 1 && sent_handle == input);
    run(100);
    notes = 0;
    s.in.buttons = PAD_BIT(PAD_B);
    run(1);
    CHECK(notes == 1 && sent[0] == 1); /* B is button 1, A 2 */
    for (int i = 0; i < 310; i++) { /* always something new: one report per interval of 30 ms, not one per tick */
        s.in.lx = (int16_t)(i + 1);
        run(1);
    }
    CHECK(notes == 11);
    busy = true;
    s.in.buttons = PAD_BIT(PAD_A);
    run(100);
    CHECK(notes == 11);
    busy = false;
    run(40);
    CHECK(notes >= 12 && sent[0] == 2);
    uint8_t d[20];
    CHECK(get(0x2A4D, 0, d, 0, 20) == HID_REPORT_SIZE_ANALOG - 1 && d[0] == 2);
    run(2000);
    CHECK(params_asked == 1);
    notes = 0;
    s.battery_percent = 55;
    run(5);
    CHECK(notes == 0 && get(0x2A19, 0, d, 0, 1) == 1 && d[0] == 55); /* not told, as it did not ask */
}

static void test_comes_back(void) {
    uint8_t before[6];
    memcpy(before, address, 6);
    tell(GAPROLE_WAITING, GAP_LINK_TERMINATED_EVENT);
    CHECK(le_link_state() == BT_RECONNECTING);
    run(5);
    CHECK(advertising && adv_data[2] == 4 && pairing_mode == GAPBOND_PAIRING_MODE_NO_PAIRING);
    le_link_stop();
    CHECK(!advertising && !adv_on);
    advertising = true; /* a host that got in at the last moment */
    link_up();
    le_link_idle();
    le_link_idle();
    CHECK(role == GAPROLE_WAITING);
    CHECK(le_link_start(&c, record, now)); /* as after USB: from the saved record */
    run(20);
    CHECK(le_link_state() == BT_RECONNECTING && host_seen && seen_host[0] == 0x40 && seen_host[12] == 1 && seen_host[15] == 1);
    CHECK(memcmp(before, address, 6) == 0 && radio_starts == 1);
    link_up();
    bonds->pairStateCB(LINK, GAPBOND_PAIRING_STATE_BONDED, SUCCESS);
    notes = 0;
    run(5);
    CHECK(le_link_state() == BT_CONNECTED && notes == 1 && !le_link_take_pairing(record)); /* it still listens, unasked */
}

static void test_another_host(void) {
    uint8_t before[6], fresh[BT_PAIRING_SIZE];
    memcpy(before, address, 6);
    CHECK(le_link_start(&c, NULL, now)); /* Pair held while connected */
    run(20);
    CHECK(le_link_state() == BT_VISIBLE && advertising && !host_seen && memcmp(before, address, 6) != 0 && adv_data[2] == 6);
    CHECK(!le_link_take_pairing(fresh));
    link_up();
    bonds->pairStateCB(LINK, GAPBOND_PAIRING_STATE_COMPLETE, SMP_PAIRING_FAILED_CONFIRM_VALUE);
    run(5);
    CHECK(le_link_state() == BT_VISIBLE && advertising); /* dropped, and waiting again */
    link_up();
    run(30010);
    CHECK(advertising); /* a host that never pairs is dropped */
    link_up();
    pair_with(0x60);
    CHECK(le_link_take_pairing(fresh) && fresh[2] == 0x60 && fresh[0] != record[0] && fresh[1] == 0);
    CHECK(le_link_start(&c, NULL, now)); /* Pair held, then given up: the saved host is still known */
    run(20);
    CHECK(!host_seen && le_link_start(&c, record, now));
    run(20);
    CHECK(host_seen && seen_host[0] == 0x40 && le_link_state() == BT_RECONNECTING && advertising);
}

static void test_dead_library(bool again) {
    failed_before = again;
    le_link_stop();
    library_dead = true;
    CHECK(le_link_start(&c, record, now));
    run(2000);
    CHECK(!gave_up);
    run(2000);
    CHECK(gave_up);
    if (again) CHECK(le_link_state() == BT_SETUP && le_link_start(&c, record, now)); /* without Bluetooth, but no more restarts */
    else CHECK(le_link_state() == BT_FAILED && !le_link_start(&c, record, now));
}

int main(void) {
    memset(record, 0xFF, sizeof record);
    c = (mode_config_t){.mode = MODE_GENERIC, .link = LINK_LE, .settings = settings_default(), .address = {0xE4, 0x17, 0xD8, 1, 2, 3}};
    s = (pad_state_t){.battery_percent = 80};
    test_map();
    test_new_host();
    test_services();
    test_reports();
    test_comes_back();
    test_another_host();
    const pid_t child = fork(); /* the failure is final, so each way it can go gets its own process */
    test_dead_library(child == 0);
    if (child == 0) return check_result();
    int status = 1;
    CHECK(child > 0 && waitpid(child, &status, 0) == child && status == 0);
    return check_result();
}
