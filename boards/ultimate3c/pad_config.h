/* What the common code in src/ needs to know about this pad. Every pad has a file of this name. */
#ifndef PAD_CONFIG_H
#define PAD_CONFIG_H

#define PAD_NAME "FreeU3C" /* what hosts show in generic mode, and the start of it in Xbox mode over USB */

#define PAD_FIRST_MODE MODE_SWITCH /* of a device that was never used; pad_mode_t. The owner's choice */
#define PAD_PROFILES 4U /* one per player light */

/* Saved data: two flash sectors, in raw addresses, that the stock app does not use. */
#define FLASH_SECTOR_SIZE 0x1000U
#define FLASH_PAGE_SIZE 256U
#define FLASH_STORE_A 0x01050000U
#define FLASH_STORE_B 0x01051000U

#define BT_PAIRING_SIZE 28U /* own address 6, host address 6, link key 16: event B5 as received */

/* Stick readings, in adc_read units. A higher voltage is right or down on every axis but left Y
 * (docs/analysis/analog-power.md). */
#define STICK_RAW_MIN 0x800U
#define STICK_RAW_MAX 0xF80U
#define STICK_CENTRE_MIN (STICK_RAW_MIN + 0x100U)
#define STICK_CENTRE_MAX 0xE00U
#define STICK_TRAVEL_DEFAULT 0x180U
#define STICK_TRAVEL_GOOD 0x100U /* a user calibration must reach at least this far on every side */
#define STICK_INVERTED {false, true, false, false} /* left X, left Y, right X, right Y */

#define PAD_ANALOG_TRIGGERS false
#define PAD_MOTION_SENSOR true

/* Always set in the live report: which microcode the radio runs. */
#ifdef RADIO_BUILT_IN
#define PAD_LIVE_FLAGS LIVE_RADIO_BUILT_IN
#else
#define PAD_LIVE_FLAGS 0U
#endif

/* The letters printed on the buttons, for choosing a mode at power-on. Elsewhere the code's names go by position:
 * PAD_A right, PAD_B bottom, PAD_X top, PAD_Y left. */
#define PRINTED_A PAD_A
#define PRINTED_B PAD_B
#define PRINTED_X PAD_X
#define PRINTED_Y PAD_Y

#endif
