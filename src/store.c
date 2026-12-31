#include "store.h"

#include <stddef.h>

#include "bytes.h"
#include "crc32.h"
#include "flash.h"
#include "p10.h"

/* Page 0 of a sector: magic, sequence number, format, settings, device, mode of each device, profile of each mode, sticks, adapter,
 * CRC of the pages after it, CRC of this page. Profiles and pairings are in those pages. */
#define MAGIC 0x43335550U
#define FORMAT 6U
/* Format 5 had three profiles of 912 bytes, the last 96 of each unused. It is read and carried over; a save writes the new one. */
#define OLD_FORMAT 5U
#define OLD_PROFILE_SIZE 912U
#define OLD_PROFILES 3U
_Static_assert(PROFILE_COUNT >= OLD_PROFILES && PROFILE_SIZE <= OLD_PROFILE_SIZE, "the old profiles must fit");
#define LOAD_TRIES 3U
#define AT_SEQUENCE 4U
#define AT_FORMAT 8U
#define AT_SETTINGS 9U
#define AT_DEVICE (AT_SETTINGS + SETTINGS_REPORT_SIZE)
#define AT_DEVICE_MODE (AT_DEVICE + 1U)
#define AT_MODE_PROFILE (AT_DEVICE_MODE + DEVICE_COUNT)
#define AT_CAL_VALID (AT_MODE_PROFILE + (uint32_t)MODE_COUNT)
#define AT_CAL (AT_CAL_VALID + 1U)
#define AT_ADAPTER (AT_CAL + 24U)
#define AT_PAGES_CRC (AT_ADAPTER + BT_PAIRING_SIZE)
#define AT_CRC (AT_PAGES_CRC + 4U)
_Static_assert(AT_CRC + 4U <= FLASH_PAGE_SIZE, "this part must fit in one page");

#define PAGES_BYTES ((uint32_t)sizeof(saved_pages_t))
#define PAIRINGS_AT ((uint32_t)offsetof(saved_pages_t, pairing))
#define OLD_PAIRINGS_AT (OLD_PROFILES * OLD_PROFILE_SIZE)
#define OLD_BYTES (OLD_PAIRINGS_AT + PAGES_BYTES - PAIRINGS_AT)
#define PAGES_FOR(bytes) (((bytes) + FLASH_PAGE_SIZE - 1U) / FLASH_PAGE_SIZE)
#define PAGES PAGES_FOR(PAGES_BYTES)
#define USED_SIZE ((1U + PAGES) * FLASH_PAGE_SIZE)
_Static_assert(USED_SIZE <= FLASH_SECTOR_SIZE, "saved data must fit in one sector");

static const uint32_t sectors[2] = {FLASH_STORE_A, FLASH_STORE_B};
static uint8_t page[FLASH_PAGE_SIZE];
static uint8_t check[FLASH_PAGE_SIZE];

static bool read_failed; /* a read of the flash since this was last cleared */
static bool blind;       /* the last load couldn't read everything, so it may have missed what is saved */

static bool read_page(uint32_t address, uint8_t *out) {
    if (flash_read_page(address, out)) return true;
    read_failed = true;
    return false;
}

static uint32_t get_u32(const uint8_t *p) {
    return get_u16le(p) | ((uint32_t)get_u16le(&p[2]) << 16);
}

static bool modes_valid(const uint8_t *mode) {
    bool good = true;
    for (uint32_t i = 0; i < DEVICE_COUNT; i++) good = good && mode[i] < (uint8_t)MODE_COUNT;
    return good;
}

static bool page_valid(const uint8_t *p) {
    return get_u32(p) == MAGIC && (p[AT_FORMAT] == FORMAT || p[AT_FORMAT] == OLD_FORMAT) && p[AT_DEVICE] < DEVICE_COUNT && modes_valid(&p[AT_DEVICE_MODE]) &&
           get_u32(&p[AT_CRC]) == ~crc32_update(CRC32_START, p, AT_CRC);
}

static uint32_t bytes_in_page(uint32_t i, uint32_t total) {
    const uint32_t left = total - i * FLASH_PAGE_SIZE;
    return left < FLASH_PAGE_SIZE ? left : FLASH_PAGE_SIZE;
}

/* Puts a page of format 5 where its bytes belong now. "at" is its place in the old data. */
static void place_old(uint8_t *out, uint32_t at, const uint8_t *data, uint32_t len) {
    for (uint32_t i = 0; i < len; i++) {
        const uint32_t from = at + i;
        const uint32_t in_profile = from % OLD_PROFILE_SIZE;
        if (from >= OLD_PAIRINGS_AT) out[from - OLD_PAIRINGS_AT + PAIRINGS_AT] = data[i];
        else if (in_profile < PROFILE_SIZE) out[from / OLD_PROFILE_SIZE * PROFILE_SIZE + in_profile] = data[i];
    }
}

/* Reads the pages after the first of a sector into *out, or only checks them if out is NULL. Uses "check". */
static bool read_pages(uint32_t sector, bool old, uint32_t crc, uint8_t *out) {
    const uint32_t total = old ? OLD_BYTES : PAGES_BYTES;
    uint32_t sum = CRC32_START;
    for (uint32_t i = 0; i < PAGES_FOR(total); i++) {
        if (!read_page(sector + (1U + i) * FLASH_PAGE_SIZE, check)) return false;
        const uint32_t len = bytes_in_page(i, total);
        sum = crc32_update(sum, check, len);
        if (out == NULL) continue;
        if (old) place_old(out, i * FLASH_PAGE_SIZE, check, len);
        else copy_bytes(&out[(size_t)i * FLASH_PAGE_SIZE], check, len);
    }
    return ~sum == crc;
}

/* The newest valid sector (0 or 1), or -1. Its first page ends up in "page". */
static int32_t find_newest(uint32_t *sequence) {
    int32_t best = -1;
    for (int32_t i = 0; i < 2; i++) {
        if (!read_page(sectors[i], check) || !page_valid(check)) continue;
        const uint32_t n = get_u32(&check[AT_SEQUENCE]);
        if (best >= 0 && (int32_t)(n - *sequence) <= 0) continue; /* also right when the number wraps */
        if (!read_pages(sectors[i], check[AT_FORMAT] == OLD_FORMAT, get_u32(&check[AT_PAGES_CRC]), NULL)) continue;
        best = i;
        *sequence = n;
    }
    if (best < 0 || (read_page(sectors[best], page) && page_valid(page))) return best;
    read_failed = true; /* it was good a moment ago */
    return -1;
}

static bool load_once(saved_t *out) {
    *out = (saved_t){.settings = settings_default()};
    fill_bytes(out->device_mode, (uint8_t)PAD_FIRST_MODE, sizeof(out->device_mode));
    fill_bytes(&out->pages.pairing[0][0][0], 0xFF, sizeof(out->pages.pairing));
    fill_bytes(out->adapter, 0xFF, sizeof(out->adapter));
    uint32_t sequence = 0;
    for (uint32_t i = 0; i < PROFILE_COUNT; i++) profile_default(&out->pages.profiles[i]);
    const int32_t newest = find_newest(&sequence);
    if (newest < 0) return false;
    if (!settings_from_report(&out->settings, &page[AT_SETTINGS], SETTINGS_REPORT_SIZE)) out->settings = settings_default();
    out->device = page[AT_DEVICE];
    copy_bytes(out->device_mode, &page[AT_DEVICE_MODE], sizeof(out->device_mode));
    for (uint32_t i = 0; i < (uint32_t)MODE_COUNT; i++) {
        const uint8_t p = page[AT_MODE_PROFILE + i];
        out->mode_profile[i] = p < PROFILE_COUNT ? p : 0U;
    }
    out->stick_cal_valid = page[AT_CAL_VALID] == 1U;
    for (uint32_t i = 0; i < 12U; i++) out->stick_cal[i / 3U][i % 3U] = get_u16le(&page[AT_CAL + 2U * i]);
    copy_bytes(out->adapter, &page[AT_ADAPTER], sizeof(out->adapter));
    const bool whole = read_pages(sectors[newest], page[AT_FORMAT] == OLD_FORMAT, get_u32(&page[AT_PAGES_CRC]), (uint8_t *)&out->pages);
    if (!whole) {
        read_failed = true; /* its checksum was right a moment ago */
        fill_bytes(&out->pages.pairing[0][0][0], 0xFF, sizeof(out->pages.pairing));
    }
    for (uint32_t i = 0; i < PROFILE_COUNT; i++) {
        if (!whole || !profile_valid(&out->pages.profiles[i])) profile_default(&out->pages.profiles[i]);
    }
    return true;
}

bool store_load(saved_t *out) {
    if (!P10_ASSERT(out != NULL)) return false;
    bool found = false;
    blind = true;
    for (uint32_t i = 0; i < LOAD_TRIES && blind; i++) {
        read_failed = false;
        found = load_once(out);
        blind = read_failed;
    }
    return found;
}

static bool blank_from(uint32_t sector, uint32_t start) {
    for (uint32_t offset = start; offset < FLASH_SECTOR_SIZE; offset += FLASH_PAGE_SIZE) {
        if (!flash_read_page(sector + offset, check)) return false;
        for (uint32_t i = 0; i < FLASH_PAGE_SIZE; i++) {
            if (check[i] != 0xFFU) return false;
        }
    }
    return true;
}

/* True if the sector is blank or starts with our mark: a save may have been cut off, or its format may be older. */
static bool may_erase(uint32_t sector) {
    if (!flash_read_page(sector, check)) return false;
    return get_u32(check) == MAGIC || blank_from(sector, 0);
}

static bool encode(const saved_t *in, uint32_t sequence) {
    fill_bytes(page, 0xFF, FLASH_PAGE_SIZE);
    put_u32(page, MAGIC);
    put_u32(&page[AT_SEQUENCE], sequence);
    page[AT_FORMAT] = FORMAT;
    if (!settings_to_report(&in->settings, &page[AT_SETTINGS], SETTINGS_REPORT_SIZE)) return false;
    page[AT_DEVICE] = in->device;
    copy_bytes(&page[AT_DEVICE_MODE], in->device_mode, sizeof(in->device_mode));
    copy_bytes(&page[AT_MODE_PROFILE], in->mode_profile, sizeof(in->mode_profile));
    page[AT_CAL_VALID] = in->stick_cal_valid ? 1U : 0U;
    for (uint32_t i = 0; i < 12U; i++) put_u16(&page[AT_CAL + 2U * i], in->stick_cal[i / 3U][i % 3U]);
    copy_bytes(&page[AT_ADAPTER], in->adapter, sizeof(in->adapter));
    put_u32(&page[AT_PAGES_CRC], ~crc32_update(CRC32_START, (const uint8_t *)&in->pages, PAGES_BYTES));
    put_u32(&page[AT_CRC], ~crc32_update(CRC32_START, page, AT_CRC));
    return page_valid(page);
}

/* Writes "page" and reads it back. */
static bool write_page(uint32_t address) {
    if (!flash_write_page(address, page) || !flash_read_page(address, check)) return false;
    for (uint32_t i = 0; i < FLASH_PAGE_SIZE; i++) {
        if (check[i] != page[i]) return false;
    }
    return true;
}

bool store_save(const saved_t *in) {
    if (!P10_ASSERT(in != NULL && in->device < DEVICE_COUNT && modes_valid(in->device_mode))) return false;
    if (blind) return false;
    uint32_t sequence = 0;
    read_failed = false;
    const int32_t newest = find_newest(&sequence);
    if (read_failed) return false; /* or the newest might be the one that gets erased */
    const uint32_t target = sectors[newest == 0 ? 1U : 0U];
    /* Before the first save both sectors must be free. After that both are ours, even if a power failure
     * during an erase left one of them in disorder. */
    if (newest < 0 && !(may_erase(sectors[0]) && may_erase(sectors[1]))) return false;
    if (!encode(in, sequence + 1U)) return false;
    if (!blank_from(target, 0) && !flash_erase_sector(target)) return false;
    /* The marked page goes first, so that a sector left half written is known to be ours. */
    if (!write_page(target)) return false;
    for (uint32_t i = 0; i < PAGES; i++) {
        fill_bytes(page, 0xFF, FLASH_PAGE_SIZE);
        copy_bytes(page, &((const uint8_t *)&in->pages)[(size_t)i * FLASH_PAGE_SIZE], bytes_in_page(i, PAGES_BYTES));
        if (!write_page(target + (1U + i) * FLASH_PAGE_SIZE)) return false;
    }
    return true;
}
