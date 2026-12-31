/* The one function we use of WCH's flash library (libISP585.a, Apache-2.0). It runs in RAM; interrupts must be off. */
#ifndef WCH_FLASH_H
#define WCH_FLASH_H

#include <stdint.h>

/* The codes for the program flash are left out on purpose: a wrong one could destroy the bootloader. */
#define CMD_FLASH_RESET 0x04U /* ends whatever the flash is doing. No parameters */
#define CMD_GET_ROM_INFO 0x06U
#define CMD_EEPROM_ERASE 0x09U
#define CMD_EEPROM_WRITE 0x0AU
#define CMD_EEPROM_READ 0x0BU
#define ROM_MAC_ADDRESS 0x7F018U

/* Returns 0 if it worked. The buffer must be in RAM and on a 4-byte boundary. */
uint32_t FLASH_EEPROM_CMD(uint8_t cmd, uint32_t address, void *buffer, uint32_t length) __attribute__((warn_unused_result));

#endif
