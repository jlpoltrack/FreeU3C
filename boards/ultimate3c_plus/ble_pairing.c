#include "ble_pairing.h"

#include <stddef.h>

#include <CH58xBLE_LIB.h>

#include "bytes.h"
#include "p10.h"
#include "pad_config.h"

/* What the library saves for a host, by its item numbers. The other items are for roles and features that we lack. */
#define ITEM_HOST 0x200U
#define ITEM_KEY 0x201U
#define ITEM_IDENTITY_KEY 0x203U
#define HOST_SIZE 16U /* address, last address, flags (2 bytes), two small numbers */
#define KEY_SIZE 28U  /* encParams_t */
#define KEY_LENGTH_AT 26U
#define IDENTITY_KEY_SIZE 16U
_Static_assert(sizeof(encParams_t) == KEY_SIZE && offsetof(encParams_t, keySize) == KEY_LENGTH_AT, "the library's key record");

/* The record. */
#define AT_SERIAL 0U
#define AT_NOTIFY 1U
#define AT_ADDRESS 2U
#define AT_FLAGS 8U
#define AT_NUMBERS 10U
#define AT_KEY 11U
#define AT_IDENTITY_KEY (AT_KEY + KEY_SIZE)
_Static_assert(AT_IDENTITY_KEY + IDENTITY_KEY_SIZE == BT_PAIRING_SIZE, "the record's layout");

typedef struct {
    uint8_t host[HOST_SIZE], key[KEY_SIZE], identity_key[IDENTITY_KEY_SIZE]; /* all 0xFF = none */
    uint8_t serial, notify;
    uint8_t saved[BT_PAIRING_SIZE];
    bool locked; /* the library only reads */
} pairing_t;

static pairing_t pairing;

static bool blank(const uint8_t *data, uint32_t size) {
    uint32_t i = 0;
    while (i < size && data[i] == 0xFFU) i++;
    return i == size;
}

static uint8_t *item(uint32_t id, uint32_t size) {
    if (id == ITEM_HOST && size == HOST_SIZE) return pairing.host;
    if (id == ITEM_KEY && size == KEY_SIZE) return pairing.key;
    if (id == ITEM_IDENTITY_KEY && size == IDENTITY_KEY_SIZE) return pairing.identity_key;
    return NULL;
}

static void pack(uint8_t *out) {
    out[AT_SERIAL] = pairing.serial;
    out[AT_NOTIFY] = pairing.notify;
    copy_bytes(&out[AT_ADDRESS], pairing.host, 6);
    copy_bytes(&out[AT_FLAGS], &pairing.host[12], 2);
    out[AT_NUMBERS] = (uint8_t)((pairing.host[14] & 0xFU) << 4 | (pairing.host[15] & 0xFU));
    copy_bytes(&out[AT_KEY], pairing.key, KEY_SIZE);
    copy_bytes(&out[AT_IDENTITY_KEY], pairing.identity_key, IDENTITY_KEY_SIZE);
}

bool ble_pairing_load(const uint8_t *record) {
    fill_bytes((uint8_t *)&pairing, 0xFF, offsetof(pairing_t, serial));
    pairing.serial = 0;
    pairing.notify = 0;
    pairing.locked = true; /* the library may still be at work with the last one */
    fill_bytes(pairing.saved, 0xFF, BT_PAIRING_SIZE);
    if (record == NULL) return false;
    const uint8_t key_length = record[AT_KEY + KEY_LENGTH_AT];
    if (key_length < GATT_MIN_ENCRYPT_KEY_SIZE || key_length > GATT_MAX_ENCRYPT_KEY_SIZE) return false;
    pairing.serial = record[AT_SERIAL];
    pairing.notify = record[AT_NOTIFY];
    copy_bytes(pairing.host, &record[AT_ADDRESS], 6);
    copy_bytes(&pairing.host[12], &record[AT_FLAGS], 2);
    pairing.host[14] = record[AT_NUMBERS] >> 4;
    pairing.host[15] = record[AT_NUMBERS] & 0xFU;
    copy_bytes(pairing.key, &record[AT_KEY], KEY_SIZE);
    copy_bytes(pairing.identity_key, &record[AT_IDENTITY_KEY], IDENTITY_KEY_SIZE);
    copy_bytes(pairing.saved, record, BT_PAIRING_SIZE);
    return true;
}

bool ble_pairing_show(void) {
    /* The library rereads its items after erasing them all, so it may think it did. */
    pairing.locked = true;
    const bStatus_t status = GAPBondMgr_SetParameter(GAPBOND_ERASE_ALLBONDS, 0, NULL);
    pairing.locked = false;
    return status == SUCCESS;
}

bool ble_pairing_take(uint8_t *out) {
    if (!P10_ASSERT(out != NULL)) return false;
    if (blank(pairing.host, 6) || blank(pairing.key, KEY_SIZE)) return false;
    pack(out);
    bool same = true;
    for (uint32_t i = 0; i < BT_PAIRING_SIZE; i++) same = same && out[i] == pairing.saved[i];
    copy_bytes(pairing.saved, out, BT_PAIRING_SIZE);
    return !same;
}

uint8_t ble_pairing_serial(void) {
    return pairing.serial;
}

void ble_pairing_set_serial(uint8_t serial) {
    pairing.serial = serial;
}

uint8_t ble_pairing_notify(void) {
    return pairing.notify;
}

void ble_pairing_set_notify(uint8_t bits) {
    pairing.notify = bits;
}

/* The library's storage functions. The linker takes these instead of the ones in the library. */
bStatus_t tmos_snv_init(void);
bStatus_t tmos_snv_write(tmosSnvId_t id, tmosSnvLen_t len, void *data);
bStatus_t tmos_snv_compact(uint8_t threshold);
void tmos_snv_notify(uint8_t now);

bStatus_t tmos_snv_init(void) {
    return SUCCESS;
}

bStatus_t tmos_snv_read(tmosSnvId_t id, tmosSnvLen_t len, void *data) {
    const uint8_t *from = item(id, len);
    if (from == NULL || blank(from, len)) return FAILURE;
    copy_bytes(data, from, len);
    return SUCCESS;
}

/* cppcheck-suppress constParameterPointer ; the library sets the type */
bStatus_t tmos_snv_write(tmosSnvId_t id, tmosSnvLen_t len, void *data) {
    uint8_t *to = item(id, len);
    if (to != NULL && !pairing.locked) copy_bytes(to, data, len);
    return SUCCESS;
}

bStatus_t tmos_snv_compact(uint8_t threshold) {
    (void)threshold;
    return SUCCESS;
}

void tmos_snv_notify(uint8_t now) {
    (void)now;
}
