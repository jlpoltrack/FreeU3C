#include "flash.h"

#include <stddef.h>

#include "p10.h"
#include "store_test.h"
#include "rom.h"
#include "soc.h"
#include "yc3121.h"

/* Raw flash access. Raw addresses are not CPU addresses (docs/yc3121.md). */
#ifndef FLASH_WRITES /* P10: set by the build */
#define FLASH_WRITES 1 /* 0 in the trial image: nothing is ever written */
#endif

#define IN_RAM __attribute__((section(".ramcode.flash"), noinline, long_call))
#define OPCODE_PROGRAM 0x02U
#define HCLK_SLOWEST_SAFE 2U /* 48 MHz: what the stock app uses when the CPU runs at 96 MHz */
#define READ_POLLS 0x10000U

typedef struct {
    uint32_t irq, clock, qspi;
} flash_guard_t;

static bool in_store(uint32_t address, uint32_t len) {
    return address % len == 0U && address >= FLASH_STORE_A && address < FLASH_STORE_B + FLASH_SECTOR_SIZE;
}

/* The stock app's preparation: no interrupts, no prefetch, no 96 MHz. */
IN_RAM static flash_guard_t flash_begin(void) {
    flash_guard_t g;
    g.irq = soc_irq_off();
    g.qspi = QSPI_CTRL;
    g.clock = SYSCTRL_HCLK_CON;
    QSPI_CTRL = g.qspi & ~0x80U;
    if ((g.clock & SYSCTRL_HCLK_MASK) == 0U) SYSCTRL_HCLK_CON = g.clock | HCLK_SLOWEST_SAFE;
    return g;
}

IN_RAM static void flash_end(flash_guard_t g) {
    SYSCTRL_HCLK_CON = g.clock;
    QSPI_CTRL = (QSPI_CTRL & ~0x80U) | (g.qspi & 0x80U);
    soc_irq_restore(g.irq); /* in flash, which can be read again by now */
}

/* One read command by DMA, bypassing the decryption that normal memory reads go through. */
/* cppcheck-suppress constParameterPointer ; the DMA writes to out */
IN_RAM static bool raw_read(uint32_t address, uint8_t *out, uint32_t len) {
    volatile uint8_t command[5]; /* byte by byte: "= {0}" would call memset, in flash */
    const uint32_t ctrl = QSPI_CTRL;
    const uint32_t opcode = (ctrl >> 16) & 0xFFU;
    const uint32_t command_len = (opcode == 0xBBU || opcode == 0xE7U || opcode == 0xEBU) ? 5U : 4U; /* quad reads */
    command[0] = (uint8_t)opcode;
    command[1] = (uint8_t)((address >> 16) & 0xFFU);
    command[2] = (uint8_t)((address >> 8) & 0xFFU);
    command[3] = (uint8_t)(address & 0xFFU);
    command[4] = 0;
    QSPI_CTRL = ctrl & 0xFCFFCFFFU;
    DMA_SRC(0) = (uint32_t)command;
    DMA_DEST(0) = (uint32_t)out;
    DMA_LEN(0) = (command_len << 16) | len;
    DMA_CONFIG(0) = 0;
    DMA_START(0) = DMA_START_RESET;
    DMA_START(0) &= (uint8_t)~DMA_START_RESET;
    DMA_START(0) = DMA_START_GO;
    bool done;
    P10_WAIT_UNTIL((DMA_STATUS(0) & DMA_STATUS_DONE) != 0U, READ_POLLS, done);
    QSPI_CTRL = ctrl;
    return done;
}

IN_RAM static bool raw_program(uint8_t *command, uint32_t address) {
    rom_flash_command(command, OPCODE_PROGRAM, address);
    return rom_flash_write_enable() != 0U && rom_flash_send(command, FLASH_PAGE_SIZE + 4U) != 0U && rom_flash_wait() != 0U;
}

IN_RAM static bool raw_erase(uint32_t address) {
    return rom_flash_erase(address) != 0U;
}

bool flash_read_page(uint32_t address, uint8_t *out) {
    if (!P10_ASSERT(out != NULL && in_store(address, FLASH_PAGE_SIZE))) return false;
    const flash_guard_t g = flash_begin();
    const bool ok = raw_read(address, out, FLASH_PAGE_SIZE);
    flash_end(g);
    return ok;
}

#ifdef STORE_TEST /* P10: only the image that tests saving looks at the rest of the flash; reading changes nothing */
bool flash_read_any(uint32_t address, uint8_t *out) {
    if (!P10_ASSERT(out != NULL && address % FLASH_PAGE_SIZE == 0U && address >= FLASH_START && address < FLASH_START + FLASH_SIZE)) return false;
    const flash_guard_t g = flash_begin();
    const bool ok = raw_read(address, out, FLASH_PAGE_SIZE);
    flash_end(g);
    return ok;
}
#endif

bool flash_write_page(uint32_t address, const uint8_t *data) {
    static uint8_t buffer[FLASH_PAGE_SIZE + 4U]; /* command, then data */
    if (!P10_ASSERT(data != NULL && in_store(address, FLASH_PAGE_SIZE))) return false;
    if (FLASH_WRITES == 0) return false;
    for (uint32_t i = 0; i < FLASH_PAGE_SIZE; i++) buffer[4U + i] = data[i];
    const flash_guard_t g = flash_begin();
    const bool ok = raw_program(buffer, address);
    flash_end(g);
    return ok;
}

bool flash_erase_sector(uint32_t address) {
    if (!P10_ASSERT(in_store(address, FLASH_SECTOR_SIZE))) return false;
    if (FLASH_WRITES == 0) return false;
    const flash_guard_t g = flash_begin();
    const bool ok = raw_erase(address);
    flash_end(g);
    return ok;
}
