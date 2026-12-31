#include "identity.h"

#include "bytes.h"
#include "rom.h"
#include "soc.h"
#include "stock_cal.h"
#include "yc3121.h"

#define OTP_ADDRESS 2U
#define STOCK_CENTRES 0x01017060U
#define STOCK_RANGES 0x01017080U
#define RECORD_SIZE 32U

void identity_address(pad_mode_t mode, uint8_t device, uint8_t out[6]) {
    static const uint8_t maker[3] = {0xE4, 0x17, 0xD8}; /* 8BitDo's, as this is their hardware */
    uint8_t unique[6] = {0};
    rom_otp_on();
    rom_otp_read(OTP_ADDRESS, unique, sizeof(unique));
    rom_otp_off();
    copy_bytes(out, maker, sizeof(maker));
    /* The unit's number as the stock app forms it, changed so that no mode reuses a stock address: hosts
     * remember the stock key for those. */
    out[3] = unique[2] ^ unique[3] ^ 0x5AU;
    out[4] = (uint8_t)((unique[1] ^ unique[4]) + device);
    out[5] = (uint8_t)((unique[0] ^ unique[5]) + (uint8_t)mode * 0x11U);
}

bool identity_stick_cal(uint16_t cal[STICK_AXES][3]) {
    uint8_t centres[RECORD_SIZE] = {0};
    uint8_t ranges[RECORD_SIZE] = {0};
    const uint32_t irq = soc_irq_off(); /* the check uses the flash controller */
    rom_otp_on();
    const uint32_t bad = rom_block_check(STOCK_CENTRES, STOCK_RANGES + RECORD_SIZE);
    rom_otp_off();
    soc_irq_restore(irq);
    if (bad != 0U) return false; /* never written, so reading it could fault */
    for (uint32_t i = 0; i < RECORD_SIZE; i++) {
        centres[i] = REG8(STOCK_CENTRES + i);
        ranges[i] = REG8(STOCK_RANGES + i);
    }
    return sticks_from_stock(centres, ranges, cal);
}
