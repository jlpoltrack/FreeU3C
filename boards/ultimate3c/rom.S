/* Calls into the chip's ROM (docs/yc3121.md). In RAM, because the flash ones are used while the flash, and
 * so all code in it, cannot be read. Up to 3 arguments. */
    .syntax unified
    .cpu cortex-m0
    .thumb
    .section .ramcode.rom, "ax", %progbits
    .align 2
    .macro rom name, address
    .thumb_func
    .global \name
    .type \name, %function
\name:
    ldr r3, 1f
    bx r3
    .align 2
1:  .word \address + 1
    .endm
    rom rom_otp_on, 0x442C
    rom rom_otp_off, 0x4480
    rom rom_otp_read, 0x449C
    rom rom_chip_id, 0x45D8
    rom rom_flash_send, 0x468C
    rom rom_flash_wait, 0x4740
    rom rom_flash_write_enable, 0x47D0
    rom rom_flash_command, 0x47E4
    rom rom_flash_erase, 0x48B4
    rom rom_power_read, 0x4D24
    rom rom_block_check, 0x513C
