/* The one pairing that WCH's Bluetooth library works with, and its packed form for the store.
 * Also stands in for the library's own storage, which would write flash by itself (tmos_snv_*). */
#ifndef BLE_PAIRING_H
#define BLE_PAIRING_H

#include <stdbool.h>
#include <stdint.h>

/* Takes over a record of BT_PAIRING_SIZE bytes, or starts empty (NULL). True if there is a usable pairing in it.
 * The library only sees it after ble_pairing_show. */
bool ble_pairing_load(const uint8_t *record) __attribute__((warn_unused_result));

/* Makes the library read the pairing. Without a link only. False if it refuses. */
bool ble_pairing_show(void) __attribute__((warn_unused_result));

/* True if the pairing is complete and not as loaded or last taken: then writes the record. */
bool ble_pairing_take(uint8_t *out) __attribute__((warn_unused_result));

/* Kept with the pairing: a number that makes the pad's address differ from its last one, and which reports the host
 * wants to be told of. */
uint8_t ble_pairing_serial(void) __attribute__((warn_unused_result));
void ble_pairing_set_serial(uint8_t serial);
uint8_t ble_pairing_notify(void) __attribute__((warn_unused_result));
void ble_pairing_set_notify(uint8_t bits);

#endif
