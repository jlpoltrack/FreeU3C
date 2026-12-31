/* WCH's Bluetooth library on this chip: start, interrupts, upkeep. le_link.c does the rest without touching the chip. */
#ifndef BLE_RADIO_H
#define BLE_RADIO_H

#include <stdbool.h>
#include <stdint.h>

/* Starts the library. Once only, as it cannot be stopped. address: least significant byte first. */
bool ble_radio_start(const uint8_t address[6]) __attribute__((warn_unused_result));

/* Lets the library work. Call it every tick while Bluetooth is in use. */
void ble_radio_task(uint32_t now_ms);

/* Not predictable. Also called by the library from its interrupts; the first call must come from the main loop. */
uint32_t ble_radio_random(void) __attribute__((warn_unused_result));

/* The library stopped working, and only a reset of the chip starts it again. True: radio_start fails from now on, so that
 * the app does that. False: that was tried already, so go on without Bluetooth. USB still works. */
bool ble_radio_give_up(void) __attribute__((warn_unused_result));

#endif
