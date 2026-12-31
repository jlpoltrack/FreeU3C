/* The two flash sectors that hold saved data. Each pad has its own flash.c, which refuses any other address:
 * a wrong erase can destroy the bootloader. Addresses and sizes: pad_config.h. */
#ifndef FLASH_H
#define FLASH_H

#include <stdbool.h>
#include <stdint.h>

#include "pad_config.h"

/* Whole pages inside a store sector; interrupts are off meanwhile. */
bool flash_read_page(uint32_t address, uint8_t *out) __attribute__((warn_unused_result));
bool flash_write_page(uint32_t address, const uint8_t *data) __attribute__((warn_unused_result));
bool flash_erase_sector(uint32_t address) __attribute__((warn_unused_result));

#endif
