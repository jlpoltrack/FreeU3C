/* Test image: does saving work, and does it touch nothing else? docs/second-session.md, part S. The only test image that writes flash, and
 * only in the two store sectors: flash.c refuses any other address. After a STOP it neither writes nor erases until the next start. */
#include "store_test.h"

#include <stddef.h>

#include "bytes.h"
#include "console_menu.h"
#include "crc32.h"
#include "flash.h"
#include "pad_config.h"
#include "soc.h"
#include "store.h"
#include "usb_console.h"

#define SECTORS (FLASH_SIZE / FLASH_SECTOR_SIZE)
#define PAGES (FLASH_SECTOR_SIZE / FLASH_PAGE_SIZE)
#define PER_LINE 4U
#define APP_SECTOR 0x0101C000U /* filled with parts of our app, in the chip's own order */
#define APP_USED_MIN 3072U
#define APP_SAME_MAX 1024U /* chance gives about 16 */
#define BOTH 3U            /* store sectors as bits */
#define SAVES 3U           /* A, B, then A again, which has to be erased first */
#define WORD_MS 30000U
#define STORE_MAGIC 0x43335550U /* as in store.c */

typedef enum { BLANK, PATTERN, TEST_SAVE, REAL_SAVE, UNKNOWN } content_t;
typedef enum { NOT_CHECKED, READY, LEFTOVER, STOPPED } state_t;

static const uint8_t mark[] = {'s', 't', 'o', 'r', 'e', 't', 'e', 's', 't'};
static const uint32_t stores[2] = {FLASH_STORE_A, FLASH_STORE_B};
static uint32_t before[SECTORS];
static uint8_t page[FLASH_PAGE_SIZE];
static uint8_t want[FLASH_PAGE_SIZE];
static saved_t wanted, got;
static content_t content[2];
static state_t state;

static bool passed(bool ok, const char *what) {
    console_text(ok ? "ok:   " : "STOP: ");
    console_text(what);
    console_text("\n");
    console_flush();
    if (!ok) state = STOPPED;
    return ok;
}

static void address_line(const char *name, uint32_t address) {
    console_text(name);
    console_hex(address, 8);
    console_text("\n");
}

static uint8_t pattern(uint32_t i) {
    return (uint8_t)(0x5AU + 37U * i);
}

static bool sector_crc(uint32_t sector, uint32_t *crc) {
    uint32_t sum = CRC32_START;
    for (uint32_t i = 0; i < PAGES; i++) {
        if (!flash_read_any(FLASH_START + sector * FLASH_SECTOR_SIZE + i * FLASH_PAGE_SIZE, page)) return false;
        sum = crc32_update(sum, page, FLASH_PAGE_SIZE);
    }
    *crc = ~sum;
    console_poll();
    return true;
}

/* Reads the whole flash again. Only the store sectors in may_change may differ from "before". */
static bool rest_unchanged(uint32_t may_change) {
    uint32_t wrong = 0;
    for (uint32_t i = 0; i < SECTORS; i++) {
        const uint32_t address = FLASH_START + i * FLASH_SECTOR_SIZE;
        const bool allowed = (address == stores[0] && (may_change & 1U) != 0U) || (address == stores[1] && (may_change & 2U) != 0U);
        uint32_t crc = 0;
        const bool read = sector_crc(i, &crc);
        if (read && (allowed || crc == before[i])) continue;
        wrong++;
        address_line(read ? "changed: " : "not readable: ", address);
    }
    return wrong == 0U;
}

/* True if the sector holds "want" in its first page and nothing else. */
static bool sector_is_want(uint32_t sector) {
    uint32_t wrong = 0;
    for (uint32_t i = 0; i < PAGES; i++) {
        if (!flash_read_any(sector + i * FLASH_PAGE_SIZE, page)) return false;
        for (uint32_t k = 0; k < FLASH_PAGE_SIZE; k++) wrong += page[k] != (i == 0U ? want[k] : 0xFFU) ? 1U : 0U;
    }
    if (wrong != 0U) console_line("wrong bytes in the sector: ", wrong);
    return wrong == 0U;
}

/* What a sector holds. A test pattern may be half written: then some bits are still 1. */
static content_t look(uint32_t sector) {
    uint32_t used = 0;
    uint32_t used_later = 0;
    uint32_t strange = 0;
    for (uint32_t i = 0; i < PAGES; i++) {
        const uint32_t at = (PAGES - 1U - i) * FLASH_PAGE_SIZE; /* page 0 last, so that it stays in "page" */
        if (!flash_read_any(sector + at, page)) return UNKNOWN;
        used_later = used;
        for (uint32_t k = 0; k < FLASH_PAGE_SIZE; k++) used += page[k] != 0xFFU ? 1U : 0U;
    }
    if (used == 0U) return BLANK;
    for (uint32_t k = 0; k < FLASH_PAGE_SIZE; k++) strange += (page[k] & pattern(k)) != pattern(k) ? 1U : 0U;
    if (used_later == 0U && strange == 0U) return PATTERN;
    if ((get_u16le(page) | ((uint32_t)get_u16le(&page[2]) << 16)) != STORE_MAGIC) return UNKNOWN;
    for (uint32_t at = 0; at + sizeof(mark) <= FLASH_PAGE_SIZE; at++) {
        uint32_t same = 0;
        while (same < sizeof(mark) && page[at + same] == mark[same]) same++;
        if (same == sizeof(mark)) return TEST_SAVE;
    }
    return REAL_SAVE;
}

static uint32_t count_used(uint32_t sector) {
    uint32_t used = 0;
    for (uint32_t i = 0; i < PAGES; i++) {
        if (!flash_read_any(sector + i * FLASH_PAGE_SIZE, page)) return 0;
        for (uint32_t k = 0; k < FLASH_PAGE_SIZE; k++) used += page[k] != 0xFFU ? 1U : 0U;
    }
    return used;
}

/* Are these really raw reads? Where our app is, the chip's own view must be full, and differ from what the CPU sees at that address. */
static bool reads_are_raw(void) {
    const volatile uint8_t *const cpu = (const volatile uint8_t *)APP_SECTOR; // NOLINT(performance-no-int-to-ptr)
    uint32_t used = 0;
    uint32_t same = 0;
    for (uint32_t i = 0; i < PAGES; i++) {
        if (!flash_read_any(APP_SECTOR + i * FLASH_PAGE_SIZE, page)) return false;
        for (uint32_t k = 0; k < FLASH_PAGE_SIZE; k++) {
            used += page[k] != 0xFFU ? 1U : 0U;
            same += page[k] == cpu[i * FLASH_PAGE_SIZE + k] ? 1U : 0U;
        }
    }
    console_line("our app, raw: bytes not FF of 4096: ", used);
    console_line("the same as the CPU sees there: ", same);
    console_line("stock's settings at 0107d000, bytes not FF: ", count_used(0x0107D000U));
    console_line("stock's pairing at 0107e000, bytes not FF: ", count_used(0x0107E000U));
    return used >= APP_USED_MIN && same <= APP_SAME_MAX;
}

/* Fills "before" and prints it, so that the computer can compare it across a restart. */
static bool scan(void) {
    bool ok = true;
    for (uint32_t i = 0; i < SECTORS; i++) {
        ok = sector_crc(i, &before[i]) && ok;
        if (i % PER_LINE == 0U) {
            console_text("crc ");
            console_hex(FLASH_START + i * FLASH_SECTOR_SIZE, 8);
        }
        console_text(" ");
        console_hex(before[i], 8);
        if (i % PER_LINE != PER_LINE - 1U) continue;
        console_text("\n");
        console_flush();
    }
    return ok;
}

static void step_check(void) {
    static const char *const name[] = {"blank", "our test pattern", "a test save", "REAL SETTINGS", "UNKNOWN DATA"};
    if (state == STOPPED) {
        console_text("STOP: stopped earlier; restart with g first\n");
        return;
    }
    if (!passed(reads_are_raw(), "raw reads show the chip's own data")) return;
    if (!passed(scan(), "whole flash read")) return;
    if (!passed(rest_unchanged(0), "read again, all the same")) return;
    bool known = true;
    bool blank = true;
    for (uint32_t i = 0; i < 2U; i++) {
        content[i] = look(stores[i]);
        console_text(i == 0U ? "sector A holds: " : "sector B holds: ");
        console_text(name[content[i]]);
        console_text("\n");
        known = known && content[i] <= TEST_SAVE;
        blank = blank && content[i] == BLANK;
    }
    if (!passed(known, "nothing foreign in the two sectors")) return;
    state = blank ? READY : LEFTOVER;
    console_text(blank ? "CHECK PASSED\n" : "LEFTOVER of a test\n");
}

/* The whole word must come, so that a stray key can't start anything. */
static bool confirmed(void) {
    static const char word[] = "WRITE";
    uint32_t n = 0;
    console_text("this writes flash. Type WRITE within 30 s\n");
    console_flush();
    const uint32_t start = soc_millis();
    while (n < sizeof(word) - 1U && soc_millis() - start < WORD_MS) {
        console_poll();
        const char key = console_key();
        if (key == '\0') continue;
        if (key != word[n]) break;
        n++;
    }
    if (n == sizeof(word) - 1U) return true;
    console_text("not confirmed: nothing written\n");
    return false;
}

static bool write_want(uint32_t i, const char *what) {
    const bool written = flash_write_page(stores[i], want);
    const bool right = sector_is_want(stores[i]);
    const bool rest = rest_unchanged(1U << i); /* also after a failure: it shows where the bytes went */
    return passed(written && right && rest, what);
}

/* First a single byte, without an erase: if the address goes wrong, that is all the harm. */
static bool try_sector(uint32_t i) {
    address_line("sector ", stores[i]);
    fill_bytes(want, 0xFF, sizeof(want));
    want[0] = pattern(0);
    if (!write_want(i, "one byte written, all else unchanged")) return false;
    for (uint32_t k = 0; k < sizeof(want); k++) want[k] = pattern(k);
    if (!write_want(i, "one page written, all else unchanged")) return false;
    fill_bytes(want, 0xFF, sizeof(want));
    const bool erased = flash_erase_sector(stores[i]);
    const bool blank = sector_is_want(stores[i]);
    return passed(rest_unchanged(0) && erased && blank, "erased, all as at the start");
}

static void make_save(uint32_t n) {
    wanted = (saved_t){.settings = settings_default(), .device = (uint8_t)n, .device_mode = {MODE_GENERIC}};
    wanted.settings.rumble_percent = (uint8_t)(10U * n);
    copy_bytes(wanted.adapter, mark, sizeof(mark));
    for (uint32_t i = 0; i < PROFILE_COUNT; i++) profile_default(&wanted.pages.profiles[i]);
    for (uint32_t d = 0; d < DEVICE_COUNT; d++) {
        for (uint32_t m = 0; m < (uint32_t)MODE_COUNT; m++) fill_bytes(wanted.pages.pairing[d][m], (uint8_t)(n + 16U * d + m), BT_PAIRING_SIZE);
    }
}

static bool loads_back(uint32_t n) {
    make_save(n);
    if (!store_load(&got) || got.device != wanted.device || got.settings.rumble_percent != wanted.settings.rumble_percent) return false;
    const uint8_t *const a = (const uint8_t *)&got.pages;
    const uint8_t *const b = (const uint8_t *)&wanted.pages;
    uint32_t wrong = 0;
    for (uint32_t i = 0; i < sizeof(got.pages); i++) wrong += a[i] != b[i] ? 1U : 0U;
    return wrong == 0U;
}

static bool try_saving(void) {
    if (!passed(!store_load(&got), "nothing saved yet")) return false;
    for (uint32_t n = 1; n <= SAVES; n++) {
        make_save(n);
        const uint32_t start = soc_millis();
        const bool saved = store_save(&wanted);
        console_line("save took ms by our clock, which stops while interrupts are off: ", soc_millis() - start);
        if (!passed(saved && loads_back(n), "saved and loaded")) return false;
    }
    return passed(rest_unchanged(BOTH), "all else unchanged");
}

static void step_write(void) {
    if (state != READY) {
        console_text("nothing done: first key 1, and it must pass\n");
        return;
    }
    if (!confirmed()) return;
    state = NOT_CHECKED;
    if (!try_sector(0) || !try_sector(1) || !try_saving()) return;
    console_text("WRITE PASSED. Next: g, 1, 3\n");
}

static void step_clear(void) {
    if (state != LEFTOVER) {
        console_text("nothing to clear: first key 1, and it must find a leftover\n");
        return;
    }
    if (content[0] == TEST_SAVE && content[1] == TEST_SAVE) console_text(loads_back(SAVES) ? "SAVED DATA CAME BACK\n" : "saved data is not whole\n");
    if (!confirmed()) return;
    state = NOT_CHECKED;
    fill_bytes(want, 0xFF, sizeof(want));
    for (uint32_t i = 0; i < 2U; i++) {
        if (content[i] == BLANK) continue;
        const bool erased = flash_erase_sector(stores[i]);
        if (!passed(erased && sector_is_want(stores[i]), i == 0U ? "sector A erased" : "sector B erased")) return;
    }
    if (passed(rest_unchanged(BOTH), "all else unchanged")) console_text("CLEARED\n");
}

const console_step_t console_steps[] = {
    {'1', false, "check, only reads", step_check},
    {'2', false, "test writing, after 1 has passed", step_write},
    {'3', false, "clear what a test left, after 1 has found it", step_clear},
    {'g', false, "restart", console_restart},
    {'j', false, "jump to boot mode", console_boot},
};
const uint32_t console_step_count = sizeof(console_steps) / sizeof(console_steps[0]);
