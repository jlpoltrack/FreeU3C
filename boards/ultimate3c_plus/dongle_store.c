#include "dongle_store.h"

#include <stddef.h>

#include "bytes.h"
#include "crc32.h"
#include "flash.h"
#include "p10.h"
#include "pad_config.h"

/* First page of a sector: magic, sequence number, value, CRC. The sectors are written in turn. */
#define MAGIC 0x444E4744U
#define AT_SEQUENCE 4U
#define AT_VALUE 8U
#define AT_CRC 12U

static const uint32_t sectors[2] = {FLASH_STORE_A, FLASH_STORE_B};
static uint8_t page[FLASH_PAGE_SIZE];

static uint32_t get_u32(const uint8_t *p) {
    return get_u16le(p) | ((uint32_t)get_u16le(&p[2]) << 16);
}

static bool read_valid(uint32_t sector) {
    return flash_read_page(sector, page) && get_u32(page) == MAGIC &&
           get_u32(&page[AT_CRC]) == ~crc32_update(CRC32_START, page, AT_CRC);
}

/* The sector with the newest data, or -1. */
static int32_t find(uint32_t *sequence, uint32_t *value) {
    int32_t best = -1;
    for (int32_t i = 0; i < 2; i++) {
        if (!read_valid(sectors[i])) continue;
        const uint32_t n = get_u32(&page[AT_SEQUENCE]);
        if (best >= 0 && (int32_t)(n - *sequence) <= 0) continue;
        best = i;
        *sequence = n;
        *value = get_u32(&page[AT_VALUE]);
    }
    return best;
}

static bool may_erase(uint32_t sector) {
    if (!flash_read_page(sector, page)) return false;
    bool ours = get_u32(page) == MAGIC;
    for (uint32_t offset = 0; !ours && offset < FLASH_SECTOR_SIZE; offset += FLASH_PAGE_SIZE) {
        if (!flash_read_page(sector + offset, page)) return false;
        for (uint32_t i = 0; i < FLASH_PAGE_SIZE; i++) {
            if (page[i] != 0xFFU) return false;
        }
    }
    return true;
}

bool dongle_store_load(uint32_t *value) {
    uint32_t sequence = 0;
    return P10_ASSERT(value != NULL) && find(&sequence, value) >= 0;
}

bool dongle_store_save(uint32_t value) {
    uint32_t sequence = 0, old = 0;
    const uint32_t target = sectors[find(&sequence, &old) == 0 ? 1U : 0U];
    if (!may_erase(target) || !flash_erase_sector(target)) return false;
    fill_bytes(page, 0xFF, FLASH_PAGE_SIZE);
    put_u32(page, MAGIC);
    put_u32(&page[AT_SEQUENCE], sequence + 1U);
    put_u32(&page[AT_VALUE], value);
    put_u32(&page[AT_CRC], ~crc32_update(CRC32_START, page, AT_CRC));
    return flash_write_page(target, page) && read_valid(target) && get_u32(&page[AT_VALUE]) == value;
}
