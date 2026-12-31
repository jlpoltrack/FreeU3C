/* A made-up pad with 16-bit sticks and a larger pairing record: see other_pad in CMakeLists.txt. */
#ifndef PAD_CONFIG_H
#define PAD_CONFIG_H

#define PAD_NAME "Other pad"
#define PAD_FIRST_MODE MODE_DS4
#define PAD_PROFILES 3U

#define FLASH_SECTOR_SIZE 0x1000U
#define FLASH_PAGE_SIZE 256U
#define FLASH_STORE_A 0x1000U
#define FLASH_STORE_B 0x2000U

#define BT_PAIRING_SIZE 48U

#define STICK_RAW_MIN 0x100U
#define STICK_RAW_MAX 0xFF00U
#define STICK_CENTRE_MIN 0x6000U
#define STICK_CENTRE_MAX 0xA000U
#define STICK_TRAVEL_DEFAULT 0x4000U
#define STICK_TRAVEL_GOOD 0x2000U
#define STICK_INVERTED {false, false, false, false}

#define PAD_ANALOG_TRIGGERS true
#define PAD_MOTION_SENSOR false

/* The letters printed on the buttons, for choosing a mode at power-on. Elsewhere the code's names go by position:
 * PAD_A right, PAD_B bottom, PAD_X top, PAD_Y left. */
#define PRINTED_A PAD_A
#define PRINTED_B PAD_B
#define PRINTED_X PAD_X
#define PRINTED_Y PAD_Y

#define PAD_LIVE_FLAGS 0U

#endif
