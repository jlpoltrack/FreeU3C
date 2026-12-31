/* Saved data on simulated flash: power cuts, foreign data, wear order. */
#include <string.h>

#include "check.h"
#include "crc32.h"
#include "flash.h"
#include "store.h"

static uint8_t flash[2][FLASH_SECTOR_SIZE];
static int budget; /* flash operations left before the power fails */
static int erases;
static int bad_reads; /* so many reads fail, after good_reads that work */
static int good_reads;
#define PAGES (1 + (int)((sizeof(saved_pages_t) + FLASH_PAGE_SIZE - 1U) / FLASH_PAGE_SIZE))

static uint8_t *at(uint32_t address) { return &flash[address >= FLASH_STORE_B ? 1 : 0][address % FLASH_SECTOR_SIZE]; }

bool flash_read_page(uint32_t address, uint8_t *out) {
    if (bad_reads > 0 && good_reads-- <= 0) {
        bad_reads--;
        return false;
    }
    memcpy(out, at(address), FLASH_PAGE_SIZE);
    return true;
}
bool flash_erase_sector(uint32_t address) {
    if (budget-- <= 0) return false;
    memset(at(address), 0xFF, FLASH_SECTOR_SIZE);
    erases++;
    return true;
}
bool flash_write_page(uint32_t address, const uint8_t *data) {
    const bool whole = budget-- > 0;
    for (uint32_t i = 0; i < (whole ? FLASH_PAGE_SIZE : 40U); i++) at(address)[i] &= data[i];
    return whole;
}

static bool same(const saved_t *a, const saved_t *b) {
    return a->settings.bt_report_ms == b->settings.bt_report_ms && a->device == b->device && memcmp(a->device_mode, b->device_mode, sizeof a->device_mode) == 0 && memcmp(a->mode_profile, b->mode_profile, sizeof a->mode_profile) == 0 && a->stick_cal_valid == b->stick_cal_valid &&
           memcmp(a->stick_cal, b->stick_cal, sizeof a->stick_cal) == 0 && memcmp(&a->pages, &b->pages, sizeof a->pages) == 0;
}

static void put32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

/* Data of the format before, with three profiles of 912 bytes: all is carried over, and the first save writes the new format. */
static void test_old_format(void) {
    enum { PROFILES = 3, SIZE = 912, PAIRINGS = DEVICE_COUNT * MODE_COUNT * BT_PAIRING_SIZE };
    static uint8_t old[PROFILES * SIZE + PAIRINGS];
    static saved_t s, got;
    memset(flash, 0xFF, sizeof flash);
    budget = 1000;
    CHECK(!store_load(&s));
    s.device = 2;
    s.settings.profile = 2;
    for (unsigned i = 0; i < PROFILES; i++) {
        s.pages.profiles[i].left_dead_zone = (uint8_t)(10 + i);
        s.pages.profiles[i].slow_buttons = PAD_BIT(i);
        s.pages.profiles[i].shift_map[21] = PAD_BIT(i + 1U); /* the last used bytes */
        memcpy(&old[(size_t)i * SIZE], &s.pages.profiles[i], PROFILE_SIZE);
    }
    for (unsigned i = 0; i < PAIRINGS; i++) (&s.pages.pairing[0][0][0])[i] = (uint8_t)(i * 7U);
    memcpy(&old[(size_t)PROFILES * SIZE], s.pages.pairing, PAIRINGS);
    CHECK(store_save(&s));
    memset(&flash[0][FLASH_PAGE_SIZE], 0xFF, FLASH_SECTOR_SIZE - FLASH_PAGE_SIZE);
    memcpy(&flash[0][FLASH_PAGE_SIZE], old, sizeof old);
    const unsigned crcs = 61U + BT_PAIRING_SIZE;
    flash[0][8] = 5;
    put32(&flash[0][crcs], ~crc32_update(CRC32_START, old, sizeof old));
    put32(&flash[0][crcs + 4U], ~crc32_update(CRC32_START, flash[0], crcs + 4U));
    CHECK(store_load(&got) && same(&s, &got) && got.settings.profile == 2);
    budget = 5;
    CHECK(!store_save(&s) && store_load(&got) && same(&s, &got)); /* power fails: the old data is still there */
    budget = 1000;
    s.device = 1;
    CHECK(store_save(&s) && store_load(&got) && same(&s, &got) && flash[0][8] == 5 && flash[1][8] == 6);
    CHECK(store_save(&s) && store_load(&got) && same(&s, &got) && flash[0][8] == 6);
}

/* A flash that can't be read for a while: tried again, and never taken for an empty one, which would be saved over. */
static void test_failed_reads(void) {
    static saved_t s, got, blank;
    static uint8_t before[2][FLASH_SECTOR_SIZE];
    memset(flash, 0xFF, sizeof flash);
    CHECK(!store_load(&blank));
    s = blank;
    s.device = 1;
    CHECK(store_save(&s));
    s.device = 3;
    s.pages.pairing[3][4][0] = 9;
    CHECK(store_save(&s));
    memcpy(before, flash, sizeof flash);
    for (int good = 0; good < 40; good++) { /* one bad read anywhere in the load */
        good_reads = good;
        bad_reads = 1;
        CHECK(store_load(&got) && same(&s, &got));
    }
    good_reads = 0;
    bad_reads = 1000;
    CHECK(!store_load(&got) && same(&blank, &got));
    bad_reads = 0; /* readable again, but this run has only the defaults */
    CHECK(!store_save(&got) && memcmp(before, flash, sizeof flash) == 0);
    CHECK(store_load(&got) && same(&s, &got));
    for (int good = 0; good < PAGES + 1; good++) { /* while it looks for the newest: nothing is written */
        good_reads = good;
        bad_reads = 1;
        CHECK(!store_save(&s) && memcmp(before, flash, sizeof flash) == 0);
    }
    bad_reads = 0;
    CHECK(store_save(&s) && store_load(&got) && same(&s, &got));
}

int main(void) {
    saved_t s, got;
    memset(flash, 0xFF, sizeof flash);
    budget = 1000;
    CHECK(!store_load(&s) && s.device == 0 && s.device_mode[0] == PAD_FIRST_MODE && s.device_mode[3] == PAD_FIRST_MODE && s.settings.bt_report_ms == 8 && s.pages.pairing[3][4][27] == 0xFF);
    for (int i = 0; i < 20; i++) { /* saves alternate, and the newest wins */
        s.pages.pairing[i % 4][i % 5][i] = (uint8_t)i;
        s.device = (uint8_t)(i % 4);
        s.device_mode[i % 4] = (uint8_t)(i % 5);
        s.mode_profile[i % 4] = (uint8_t)(i % 3);
        s.pages.profiles[i % 3].map[PAD_L4 + i % 4] = PAD_BIT(i % 8);
        s.pages.profiles[2].step[3][MACRO_STEPS - 1U] = 0;
        s.stick_cal[3][2] = (uint16_t)(1000 + i);
        s.stick_cal_valid = (i & 1) != 0;
        CHECK(store_save(&s) && store_load(&got) && same(&s, &got));
    }
    CHECK(erases == 18); /* blank sectors are not erased */
    for (int cut = 0; cut < 1 + PAGES; cut++) { /* power fails before the erase, or during one of the writes */
        saved_t next = s;
        next.device_mode[1] = MODE_DS4;
        next.pages.pairing[2][1][0] = 7;
        next.settings.bt_report_ms = 33;
        for (int i = 0; i < 3; i++) next.pages.profiles[i].left_dead_zone = 20;
        next.pages.profiles[PROFILE_COUNT - 1U].macro[3].steps = MACRO_STEPS; /* so that no page is blank */
        for (unsigned i = 0; i < MACRO_STEPS; i++) next.pages.profiles[PROFILE_COUNT - 1U].step[3][i] = 5U << 22 | 1U;
        budget = cut;
        CHECK(!store_save(&next));
        CHECK(store_load(&got) && same(&s, &got));
        budget = 1000;
    }
    CHECK(store_save(&s) && store_load(&got));
    for (int cut = 0; cut < PAGES; cut++) { /* the same during the very first save */
        memset(flash, 0xFF, sizeof flash);
        budget = cut;
        CHECK(!store_save(&s) && !store_load(&got));
        budget = 1000;
        CHECK(store_save(&s) && store_load(&got) && same(&s, &got));
    }
    memset(flash, 0xFF, sizeof flash);
    flash[0][3000] = 0x55; /* something else lives here: never erased */
    erases = 0;
    CHECK(!store_save(&s) && erases == 0 && flash[0][3000] == 0x55);
    memset(flash, 0xFF, sizeof flash);
    flash[1][0] = 0x55; /* the same for the sector that the first save doesn't use */
    CHECK(!store_save(&s) && erases == 0);
    flash[1][0] = 0xFF;
    CHECK(store_save(&s));
    memset(flash[1], 0x5A, sizeof flash[1]); /* an erase cut short: saving must go on working */
    s.device_mode[0] = MODE_XBOX;
    CHECK(store_save(&s) && store_load(&got) && same(&s, &got));
    s.device_mode[2] = MODE_COUNT;
    CHECK(!store_save(&s));
    s.device_mode[2] = 0;
    s.device = DEVICE_COUNT;
    CHECK(!store_save(&s));
    test_old_format();
    test_failed_reads();
    return check_result();
}
