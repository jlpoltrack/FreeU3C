#include "identity.h"

#include "bytes.h"
#include "identity_ch585.h"
#include "soc.h"
#include "stock_cal.h"
#include "wch_flash.h"

#define STOCK_STICKS 0x200U /* in the data flash */
#define STOCK_TRIGGERS 0x220U

static bool read(uint8_t cmd, uint32_t address, uint32_t *out, uint32_t len) {
    const uint32_t irq = soc_irq_off();
    const bool ok = FLASH_EEPROM_CMD(cmd, address, out, len) == 0U;
    soc_irq_restore(irq);
    return ok;
}

void identity_address(pad_mode_t mode, uint8_t device, uint8_t out[6]) {
    static const uint8_t maker[3] = {0xE4, 0x17, 0xD8}; /* 8BitDo's, as this is their hardware */
    uint32_t unique[2] = {0};
    /* The chip's own number. If it cannot be read, this pad shares its address with others like it. */
    if (!read(CMD_GET_ROM_INFO, ROM_MAC_ADDRESS, unique, 0)) unique[0] = 0;
    copy_bytes(out, maker, sizeof(maker));
    /* Changed so that no mode reuses a stock address: hosts remember the stock key for those. */
    out[3] = (uint8_t)((unique[0] >> 16) ^ 0x5AU);
    out[4] = (uint8_t)((unique[0] >> 8) + device);
    out[5] = (uint8_t)(unique[0] + (uint32_t)mode * 0x11U);
}

bool identity_stick_cal(uint16_t cal[STICK_AXES][3]) {
    uint32_t record[STOCK_STICKS_SIZE / 4U] = {0};
    if (!read(CMD_EEPROM_READ, STOCK_STICKS, record, STOCK_STICKS_SIZE)) return false;
    return sticks_from_stock((const uint8_t *)record, cal);
}

void identity_trigger_cal(trigger_cal_t cal[2]) {
    uint32_t record[STOCK_TRIGGERS_SIZE / 4U] = {0};
    cal[0] = (trigger_cal_t){0x3500, 0x4800};
    cal[1] = cal[0];
    if (!read(CMD_EEPROM_READ, STOCK_TRIGGERS, record, STOCK_TRIGGERS_SIZE)) return;
    /* Not believable: the defaults stay. */
    if (!triggers_from_stock((const uint8_t *)record, cal)) return;
}
