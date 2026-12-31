/* For the image storetest: raw reads of the whole flash. Writing stays limited to the two store sectors. */
#ifndef STORE_TEST_H
#define STORE_TEST_H

#include <stdbool.h>
#include <stdint.h>

#define FLASH_START 0x01000000U
#define FLASH_SIZE 0x100000U

/* One whole page, anywhere. */
bool flash_read_any(uint32_t address, uint8_t *out) __attribute__((warn_unused_result));

#endif
