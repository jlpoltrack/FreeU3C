#include "ble_gatt.h"

#include <stddef.h>

#include <CH58xBLE_LIB.h>

#include "ble_pairing.h"
#include "bytes.h"
#include "hid_map.h"
#include "p10.h"

#define REPORTS_MAX 7U
#define ATTRIBUTES_MAX (9U + 7U + 4U * REPORTS_MAX) /* IDs and battery, HID service without reports, reports */
#define LINKS 4U /* entries the library may use of a gattCharCfg_t list; it needs one per link, and there is one link */
#define NOTIFY_BATTERY 0x80U /* in the saved bits; the input reports have the lower ones, by their place in "reports" */
#define FEATURE_MAX 64U

/* What an attribute is. The first ones share their numbers with uuids[]. */
typedef enum {
    T_SERVICE, T_CHARACTERISTIC, T_NOTIFY, T_REFERENCE, T_MAKER, T_IDS, T_BATTERY, T_INFORMATION, T_MAP, T_CONTROL, T_REPORT,
    T_COUNT
} type_t;

static const uint8_t uuids[T_COUNT][2] = {
    {0x00, 0x28}, {0x03, 0x28}, {0x02, 0x29}, {0x08, 0x29}, /* service, characteristic, configuration, report reference */
    {0x29, 0x2A}, {0x50, 0x2A},                             /* maker's name, PnP ID */
    {0x19, 0x2A},                                           /* battery level */
    {0x4A, 0x2A}, {0x4B, 0x2A}, {0x4C, 0x2A}, {0x4D, 0x2A}, /* HID information, report map, control point, report */
};

#define READ GATT_PERMIT_READ
#define READ_SECURE GATT_PERMIT_ENCRYPT_READ
#define WRITE_SECURE GATT_PERMIT_ENCRYPT_WRITE

typedef struct {
    gattAttribute_t attribute[ATTRIBUTES_MAX];
    uint8_t type[ATTRIBUTES_MAX];
    uint8_t index[ATTRIBUTES_MAX]; /* of the report it belongs to; REPORTS_MAX for the battery */
    uint32_t count;
    bool full;
    hid_report_t reports[REPORTS_MAX];
    uint8_t reference[REPORTS_MAX][2]; /* ID and kind, as the host reads them */
    uint32_t report_count;
    gattCharCfg_t notify[REPORTS_MAX + 1U][LINKS];
    mode_config_t *config;
    mode_identity_t identity;
    uint8_t ids[7];
    uint8_t battery;
    uint8_t feature[FEATURE_MAX]; /* with its ID. Read once, then handed out in parts */
    uint32_t feature_size;
    pad_report_t last; /* the last input report sent */
} gatt_t;

static gatt_t g;

/* pValue is not const in the library's type. It does not write through it; ble_gatt.c does not either. */
static uint8_t *value(const void *data) {
    return (uint8_t *)(uintptr_t)data;
}

static void add(type_t type, uint8_t permissions, const void *data, uint32_t index) {
    g.full = g.full || g.count >= ATTRIBUTES_MAX;
    if (g.full) return;
    g.attribute[g.count] = (gattAttribute_t){{ATT_BT_UUID_SIZE, uuids[type]}, permissions, 0, value(data)};
    g.type[g.count] = (uint8_t)type;
    g.index[g.count] = (uint8_t)index;
    g.count++;
}

/* A characteristic: its declaration, then its value. */
static void add_value(type_t type, const uint8_t *properties, uint8_t permissions, uint32_t index) {
    add(T_CHARACTERISTIC, READ, properties, index);
    add(type, permissions, NULL, index);
}

static void add_notify(uint32_t index) {
    add(T_NOTIFY, READ | WRITE_SECURE, g.notify[index], index);
}

static void add_device(void) {
    static const uint8_t device[2] = {0x0A, 0x18}, battery[2] = {0x0F, 0x18};
    static const gattAttrType_t device_service = {ATT_BT_UUID_SIZE, device}, battery_service = {ATT_BT_UUID_SIZE, battery};
    static const uint8_t readable = GATT_PROP_READ, told = GATT_PROP_READ | GATT_PROP_NOTIFY;
    add(T_SERVICE, READ, &device_service, 0);
    add_value(T_MAKER, &readable, READ, 0);
    add_value(T_IDS, &readable, READ, 0);
    add(T_SERVICE, READ, &battery_service, 0);
    add_value(T_BATTERY, &told, READ, REPORTS_MAX);
    add_notify(REPORTS_MAX);
}

static void add_hid(void) {
    static const uint8_t hid[2] = {0x12, 0x18};
    static const gattAttrType_t service = {ATT_BT_UUID_SIZE, hid};
    static const uint8_t readable = GATT_PROP_READ, writable = GATT_PROP_WRITE_NO_RSP;
    static const uint8_t input = GATT_PROP_READ | GATT_PROP_NOTIFY, feature = GATT_PROP_READ | GATT_PROP_WRITE;
    static const uint8_t output = GATT_PROP_READ | GATT_PROP_WRITE | GATT_PROP_WRITE_NO_RSP;
    add(T_SERVICE, READ, &service, 0);
    add_value(T_INFORMATION, &readable, READ_SECURE, 0);
    add_value(T_MAP, &readable, READ_SECURE, 0);
    add_value(T_CONTROL, &writable, WRITE_SECURE, 0);
    for (uint32_t i = 0; i < g.report_count; i++) {
        const uint8_t kind = g.reports[i].kind;
        g.reference[i][0] = g.reports[i].id;
        g.reference[i][1] = kind;
        if (kind == (uint8_t)HID_INPUT) {
            add_value(T_REPORT, &input, READ_SECURE, i);
            add_notify(i);
        } else {
            add_value(T_REPORT, kind == (uint8_t)HID_OUTPUT ? &output : &feature, READ_SECURE | WRITE_SECURE, i);
        }
        add(T_REFERENCE, READ, NULL, i);
    }
}

/* The library may hand out a copy, so the handle decides. ATTRIBUTES_MAX if it is not ours. */
static uint32_t find(const gattAttribute_t *a) {
    uint32_t i = 0;
    while (i < g.count && g.attribute[i].handle != a->handle) i++;
    return i < g.count ? i : ATTRIBUTES_MAX;
}

/* One part of a value. */
static uint8_t part(const uint8_t *data, uint32_t size, uint8_t *out, uint16_t *len, uint32_t offset, uint32_t max) {
    if (offset > size) return ATT_ERR_INVALID_OFFSET;
    const uint32_t left = size - offset;
    const uint32_t count = left < max ? left : max;
    if (count != 0U) copy_bytes(out, &data[offset], count);
    *len = (uint16_t)count;
    return SUCCESS;
}

static uint8_t read_report(uint32_t i, uint8_t *out, uint16_t *len, uint32_t offset, uint32_t max) {
    static const uint8_t zeros[PAD_REPORT_MAX];
    const hid_report_t *r = &g.reports[i];
    if (r->bytes >= PAD_REPORT_MAX) return ATT_ERR_UNLIKELY;
    if (r->kind == (uint8_t)HID_FEATURE) {
        if (offset == 0U) g.feature_size = mode_get_feature(g.config, r->id, g.feature, FEATURE_MAX);
        if (g.feature_size < 2U || g.feature[0] != r->id) return ATT_ERR_UNLIKELY;
        return part(&g.feature[1], g.feature_size - 1U, out, len, offset, max);
    }
    const bool sent = r->kind == (uint8_t)HID_INPUT && g.last.len == r->bytes + 1U && g.last.data[0] == r->id;
    return part(sent ? &g.last.data[1] : zeros, r->bytes, out, len, offset, max);
}

/* cppcheck-suppress constParameterCallback ; the library sets the type */
static uint8_t on_read(uint16_t link, gattAttribute_t *a, uint8_t *out, /* NOLINT(readability-function-size): as above */
                       uint16_t *len, uint16_t offset, uint16_t max, uint8_t method) {
    static const uint8_t maker[] = {'O', 'p', 'e', 'n', ' ', 'f', 'i', 'r', 'm', 'w', 'a', 'r', 'e'};
    static const uint8_t information[4] = {0x11, 0x01, 0, 0x02}; /* HID 1.11, no country, may be left without a link */
    (void)method;
    const uint32_t i = find(a);
    *len = 0;
    if (i == ATTRIBUTES_MAX) return ATT_ERR_INVALID_HANDLE;
    const uint32_t index = g.index[i];
    uint8_t two[2] = {0};
    switch (g.type[i]) {
        case T_MAKER: return part(maker, sizeof(maker), out, len, offset, max);
        case T_IDS: return part(g.ids, sizeof(g.ids), out, len, offset, max);
        case T_BATTERY: return part(&g.battery, 1, out, len, offset, max);
        case T_INFORMATION: return part(information, sizeof(information), out, len, offset, max);
        case T_MAP: return part(g.identity.hid, g.identity.hid_len, out, len, offset, max);
        case T_REFERENCE: return part(g.reference[index], 2, out, len, offset, max);
        case T_REPORT: return read_report(index, out, len, offset, max);
        case T_NOTIFY:
            put_u16(two, GATTServApp_ReadCharCfg(link, g.notify[index]));
            return part(two, 2, out, len, offset, max);
        default: return ATT_ERR_READ_NOT_PERMITTED;
    }
}

static uint8_t write_report(uint32_t i, const uint8_t *data, uint32_t len) {
    uint8_t report[PAD_REPORT_MAX + 1U];
    const hid_report_t *r = &g.reports[i];
    if (len > PAD_REPORT_MAX) return ATT_ERR_INVALID_VALUE_SIZE;
    report[0] = r->id;
    if (len != 0U) copy_bytes(&report[1], data, len);
    if (r->kind == (uint8_t)HID_FEATURE) {
        return mode_set_feature(g.config, report, len + 1U) ? (uint8_t)SUCCESS : (uint8_t)ATT_ERR_INVALID_VALUE;
    }
    if (r->kind != (uint8_t)HID_OUTPUT) return ATT_ERR_WRITE_NOT_PERMITTED;
    mode_output(g.config, report, len + 1U);
    return SUCCESS;
}

static uint8_t notify_bit(uint32_t index) {
    return index == REPORTS_MAX ? NOTIFY_BATTERY : (uint8_t)(1U << index);
}

static uint8_t write_notify(uint16_t link, uint32_t i, uint8_t *data, uint16_t len, uint16_t offset) {
    const uint32_t index = g.index[i];
    const bStatus_t status = GATTServApp_ProcessCCCWriteReq(link, &g.attribute[i], data, len, offset, GATT_CLIENT_CFG_NOTIFY);
    if (status != SUCCESS) return status;
    const uint8_t bit = notify_bit(index), before = ble_pairing_notify();
    const bool on = (GATTServApp_ReadCharCfg(link, g.notify[index]) & GATT_CLIENT_CFG_NOTIFY) != 0U;
    ble_pairing_set_notify(on ? before | bit : before & (uint8_t)~bit);
    return SUCCESS;
}

/* cppcheck-suppress constParameterCallback ; the library sets the type */
static uint8_t on_write(uint16_t link, gattAttribute_t *a, uint8_t *data, uint16_t len, uint16_t offset, uint8_t method) {
    (void)method;
    const uint32_t i = find(a);
    if (i == ATTRIBUTES_MAX) return ATT_ERR_INVALID_HANDLE;
    if (g.type[i] == (uint8_t)T_NOTIFY) return write_notify(link, i, data, len, offset);
    if (offset != 0U) return ATT_ERR_ATTR_NOT_LONG;
    if (g.type[i] == (uint8_t)T_CONTROL) return SUCCESS; /* the host sleeps or wakes: nothing to do */
    if (g.type[i] == (uint8_t)T_REPORT) return write_report(g.index[i], data, len);
    return ATT_ERR_WRITE_NOT_PERMITTED;
}

/* Hands the attributes from first to end to the library, one service at a time. */
static bool register_services(void) {
    static gattServiceCBs_t callbacks = {on_read, on_write, NULL};
    uint32_t first = 0;
    for (uint32_t i = 1; i <= g.count; i++) {
        if (i < g.count && g.type[i] != (uint8_t)T_SERVICE) continue;
        if (GATTServApp_RegisterService(&g.attribute[first], (uint16_t)(i - first), GATT_MAX_ENCRYPT_KEY_SIZE, &callbacks) !=
            SUCCESS) {
            return false;
        }
        first = i;
    }
    return true;
}

bool ble_gatt_start(mode_config_t *c) {
    if (!P10_ASSERT(c != NULL)) return false;
    g = (gatt_t){.config = c, .identity = mode_identity(c->mode, c->link), .battery = 100};
    g.ids[0] = 2; /* the maker's number is from the USB Implementers Forum */
    put_u16(&g.ids[1], g.identity.vid);
    put_u16(&g.ids[3], g.identity.pid);
    put_u16(&g.ids[5], g.identity.version);
    g.report_count = hid_map_reports(g.identity.hid, g.identity.hid_len, g.reports, REPORTS_MAX);
    if (!P10_ASSERT(g.report_count != 0U)) return false;
    add_device();
    add_hid();
    if (!P10_ASSERT(!g.full)) return false;
    ble_gatt_reset();
    return register_services();
}

void ble_gatt_reset(void) {
    for (uint32_t i = 0; i <= REPORTS_MAX; i++) GATTServApp_InitCharCfg(INVALID_CONNHANDLE, g.notify[i]);
    g.last.len = 0;
}

void ble_gatt_restore(uint16_t link) {
    for (uint32_t i = 0; i <= REPORTS_MAX; i++) {
        if ((ble_pairing_notify() & notify_bit(i)) != 0U) g.notify[i][0] = (gattCharCfg_t){link, GATT_CLIENT_CFG_NOTIFY};
    }
}

static bool wanted(uint32_t index) {
    bool on = false;
    for (uint32_t i = 0; i < LINKS; i++) {
        const gattCharCfg_t *n = &g.notify[index][i];
        on = on || (n->connHandle != INVALID_CONNHANDLE && (n->value & GATT_CLIENT_CFG_NOTIFY) != 0U);
    }
    return on;
}

bool ble_gatt_listening(void) {
    bool on = false;
    for (uint32_t i = 0; i < g.report_count; i++) on = on || wanted(i);
    return on;
}

/* Sends the value of an attribute. */
static bool notify(uint16_t link, uint32_t attribute, const uint8_t *data, uint32_t len) {
    attHandleValueNoti_t n = {.handle = g.attribute[attribute].handle, .len = (uint16_t)len};
    n.pValue = GATT_bm_alloc(link, ATT_HANDLE_VALUE_NOTI, (uint16_t)len, NULL, 0);
    if (n.pValue == NULL) return false;
    copy_bytes(n.pValue, data, len);
    if (GATT_Notification(link, &n, FALSE) == SUCCESS) return true;
    GATT_bm_free((gattMsg_t *)&n, ATT_HANDLE_VALUE_NOTI);
    return false;
}

static uint32_t find_value(type_t type, uint32_t index) {
    uint32_t i = 0;
    while (i < g.count && !(g.type[i] == (uint8_t)type && g.index[i] == index)) i++;
    return i;
}

bool ble_gatt_send(uint16_t link, const pad_report_t *r) {
    if (!P10_ASSERT(r != NULL && r->len > 1U)) return true;
    uint32_t i = 0;
    while (i < g.report_count && !(g.reports[i].kind == (uint8_t)HID_INPUT && g.reports[i].id == r->data[0])) i++;
    if (!P10_ASSERT(i < g.report_count) || !wanted(i)) return true;
    if (!notify(link, find_value(T_REPORT, i), &r->data[1], r->len - 1U)) return false;
    g.last = *r;
    return true;
}

void ble_gatt_battery(uint16_t link, uint8_t percent) {
    if (percent == g.battery) return;
    const bool told = !wanted(REPORTS_MAX) || notify(link, find_value(T_BATTERY, REPORTS_MAX), &percent, 1);
    if (told) g.battery = percent; /* else tried again */
}
