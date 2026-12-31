/* What the common code in src/ needs to know about this pad. Every pad has a file of this name. */
#ifndef PAD_CONFIG_H
#define PAD_CONFIG_H

#define PAD_NAME "FreeU3C+" /* what hosts show in generic mode, and the start of it in Xbox mode over USB */

#define PAD_FIRST_MODE MODE_GENERIC /* of a device that was never used; pad_mode_t. Over Bluetooth LE there is no Switch mode */
#define PAD_PROFILES 3U /* no more fit in a flash block beside the pairings */

/* Saved data: two blocks of the chip's 32 KB data flash, which the stock app leaves empty (docs/3c-plus.md). */
#define FLASH_SECTOR_SIZE 0x1000U
#define FLASH_PAGE_SIZE 256U
#define FLASH_STORE_A 0x5000U
#define FLASH_STORE_B 0x6000U

#define BT_PAIRING_SIZE 55U /* layout: ble_pairing.c. All of them together just fit in a flash block */

/* Stick readings: the sum of 8 samples, as in the stock app. A higher voltage is left or up on every axis. */
#define STICK_RAW_MIN 0x0100U
#define STICK_RAW_MAX 0x7F00U
#define STICK_CENTRE_MIN 0x3000U
#define STICK_CENTRE_MAX 0x5000U
#define STICK_TRAVEL_DEFAULT 0x1400U /* the stock app falls back to 0x1800 */
#define STICK_TRAVEL_GOOD 0x0C00U    /* a user calibration must reach at least this far on every side */
#define STICK_INVERTED {true, true, true, true} /* left X, left Y, right X, right Y */

#define PAD_ANALOG_TRIGGERS true
#define PAD_MOTION_SENSOR false /* none known; one that answers is still used */

/* The letters printed on the buttons, for choosing a mode at power-on. Elsewhere the code's names go by position:
 * PAD_A right, PAD_B bottom, PAD_X top, PAD_Y left. This pad has the Xbox order. */
#define PRINTED_A PAD_B
#define PRINTED_B PAD_A
#define PRINTED_X PAD_Y
#define PRINTED_Y PAD_X

#define PAD_LIVE_FLAGS LIVE_RADIO_BUILT_IN /* always set in the live report: the radio library is part of the image */

#endif
