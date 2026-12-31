/* What the pad offers a Bluetooth LE host: its reports (HID over GATT), its IDs and the battery. */
#ifndef BLE_GATT_H
#define BLE_GATT_H

#include <stdbool.h>
#include <stdint.h>

#include "mode.h"

/* Builds the services for c's mode and hands them to the library. Once only. c must stay valid. */
bool ble_gatt_start(mode_config_t *c) __attribute__((warn_unused_result));

/* A new link: nothing is sent until the host asks for it, or did so in an earlier link and ble_gatt_restore is called. */
void ble_gatt_reset(void);
void ble_gatt_restore(uint16_t link);

/* The host listens to at least one kind of input report. */
bool ble_gatt_listening(void) __attribute__((warn_unused_result));

/* False if the library has no room now: try the same report again. A report the host does not listen to is dropped. */
bool ble_gatt_send(uint16_t link, const pad_report_t *r) __attribute__((warn_unused_result));

/* Tells the host if the charge changed. */
void ble_gatt_battery(uint16_t link, uint8_t percent);

#endif
