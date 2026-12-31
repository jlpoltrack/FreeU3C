/* ROM functions (rom.S). OTP can only be read from here: writing it is permanent, so it is left out. */
#ifndef ROM_H
#define ROM_H

#include <stdint.h>

void rom_otp_on(void);
void rom_otp_off(void);
void rom_otp_read(uint32_t address, uint8_t *out, uint32_t len); /* the order as in stock v1.00 at 0x0101EBE4 */
void rom_chip_id(uint8_t *out);

/* Raw flash. Each returns 0 on failure. Interrupts must be off; use flash.c, which guards the addresses. */
uint32_t rom_flash_send(const uint8_t *data, uint32_t len);
uint32_t rom_flash_wait(void);
uint32_t rom_flash_write_enable(void);
void rom_flash_command(uint8_t *out, uint32_t opcode, uint32_t address); /* 4 bytes */
uint32_t rom_flash_erase(uint32_t address);

/* Radio power-domain register; see radio.c. */
uint32_t rom_power_read(uint32_t index);

/* 0 if every 32-byte block between these CPU addresses is valid. OTP must be on. */
uint32_t rom_block_check(uint32_t start, uint32_t end);

#endif
