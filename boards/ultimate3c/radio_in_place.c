/* Uses the microcode that the stock app left in flash. Our image ends well below it (app.ld). */
#include <stddef.h>

#include "crc32.h"
#include "p10.h"
#include "radio_source.h"
#include "rom.h"
#include "soc.h"
#include "yc3121.h"

#define BLOB_CRC 0x94BCDBEAU
#define BLOCK 32U
#define APP_START 0x01018000U /* the scan stays in the app's own flash: 128 KB */
#define APP_END 0x01038000U
#define PAGE 0x1000U
#define FIRST_WORD 0x55AA0200U /* how the blob starts */

/* A block that was erased or half written could fault when read, so the ROM checks them first. */
static bool readable(uint32_t address, uint32_t size) {
    const uint32_t irq = soc_irq_off(); /* the check uses the flash controller */
    rom_otp_on();
    const uint32_t bad = rom_block_check(address & ~(BLOCK - 1U), (address + size + BLOCK - 1U) & ~(BLOCK - 1U));
    rom_otp_off();
    soc_irq_restore(irq);
    return bad == 0U;
}

static bool is_blob(uint32_t address) {
    if (address > APP_END - RADIO_BLOB_SIZE || !readable(address, RADIO_BLOB_SIZE)) return false;
    return ~crc32_update(CRC32_START, (const uint8_t *)address, RADIO_BLOB_SIZE) == BLOB_CRC;
}

/* Only if it isn't at a known address. Both of those are multiples of 4, so others are taken to be too. Returns 0 if there is none. */
static uint32_t scan(void) {
    for (uint32_t page = APP_START; page < APP_END; page += PAGE) {
        const bool whole = readable(page, PAGE);
        soc_watchdog_kick();
        for (uint32_t at = page; at < page + PAGE; at += 4U) {
            if (!whole && at % BLOCK == 0U && !readable(at, BLOCK)) {
                at += BLOCK - 4U;
                continue;
            }
            if (*(const volatile uint32_t *)at == FIRST_WORD && is_blob(at)) return at;
        }
    }
    return 0;
}

const uint8_t *radio_source(void) {
    static const uint32_t places[] = {0x01030BC4U, 0x01030BBCU}; /* v1.01, v1.00 */
    static const uint8_t *found; /* the radio is restarted now and then: search once */
    for (uint32_t i = 0; i < sizeof(places) / sizeof(places[0]) && found == NULL; i++) {
        if (is_blob(places[i])) found = (const uint8_t *)places[i];
    }
    if (found == NULL) found = (const uint8_t *)scan(); /* 0 is NULL */
    return found;
}
