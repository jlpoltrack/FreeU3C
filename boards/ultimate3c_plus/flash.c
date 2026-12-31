#include "flash.h"

#include <stddef.h>

#include "p10.h"
#include "soc.h"
#include "wch_flash.h"

/* The saved data is in the data flash, which has addresses of its own: 0 to 0x7FFF, apart from the program. */
#ifndef FLASH_WRITES /* P10: set by the build */
#define FLASH_WRITES 1 /* 0 in the trial image: nothing is ever written */
#endif

_Static_assert(FLASH_STORE_B + FLASH_SECTOR_SIZE <= 0x7000U && FLASH_STORE_A >= 0x4000U, "the stock app uses the rest");

static uint32_t buffer[FLASH_PAGE_SIZE / 4U];

static bool in_store(uint32_t address, uint32_t len) {
    return address % len == 0U && address >= FLASH_STORE_A && address < FLASH_STORE_B + FLASH_SECTOR_SIZE;
}

static bool command(uint8_t cmd, uint32_t address, void *data, uint32_t len) {
    const uint32_t irq = soc_irq_off();
    const bool ok = FLASH_EEPROM_CMD(cmd, address, data, len) == 0U;
    soc_irq_restore(irq);
    return ok;
}

bool flash_read_page(uint32_t address, uint8_t *out) {
    if (!P10_ASSERT(out != NULL && in_store(address, FLASH_PAGE_SIZE))) return false;
    if (!command(CMD_EEPROM_READ, address, buffer, FLASH_PAGE_SIZE)) return false;
    for (uint32_t i = 0; i < FLASH_PAGE_SIZE; i++) out[i] = (uint8_t)(buffer[i / 4U] >> (8U * (i % 4U)));
    return true;
}

bool flash_write_page(uint32_t address, const uint8_t *data) {
    if (!P10_ASSERT(data != NULL && in_store(address, FLASH_PAGE_SIZE))) return false;
    if (FLASH_WRITES == 0) return false;
    for (uint32_t i = 0; i < FLASH_PAGE_SIZE / 4U; i++) buffer[i] = 0;
    for (uint32_t i = 0; i < FLASH_PAGE_SIZE; i++) buffer[i / 4U] |= (uint32_t)data[i] << (8U * (i % 4U));
    return command(CMD_EEPROM_WRITE, address, buffer, FLASH_PAGE_SIZE);
}

bool flash_erase_sector(uint32_t address) {
    if (!P10_ASSERT(in_store(address, FLASH_SECTOR_SIZE))) return false;
    if (FLASH_WRITES == 0) return false;
    return command(CMD_EEPROM_ERASE, address, NULL, FLASH_SECTOR_SIZE);
}
