#include "soc_ch585.h"

#include <stddef.h>

#include "ch585.h"
#include "wch_flash.h"

#define WATCHDOG_DIVIDER 6U  /* 32 kHz / 256 */
#define WATCHDOG_RELOAD 249U /* 2 s: both as in the stock app */
#define WATCHDOG_POLLS 100000U
#define RADIO_FAILED 0x5CU /* in RESET_KEEP after a restart for that reason */
/* While the firmware runs. In RAM, as after the watchdog neither the chip's flag nor RESET_KEEP need tell of it: as in the
 * stock app, it resets like a power-on. Two copies, outside our variables and stack: the bootloader may use one place. */
#define RUN_MARK_A 0x20017F90U
#define RUN_MARK_B 0x20012000U
#define RUNNING 0x52554E21U
#define BOOT_REQUEST REG32(0x20017F84U) /* where the stock app leaves its note for the bootloader */
#define BOOT_REQUEST_STAY 0x5A5AA5A5U
#define IRQ_BITS "0x88" /* WCH's interrupt switch, CSR 0x800 */

#ifndef SOC_SLEEPS
#define SOC_SLEEPS 1
#endif

static volatile uint32_t millis;
static void (*tick_function)(void);
static bool flag_seen, marker_seen, radio_failed_before, radio_failed;

static uint32_t safe_begin(void) {
    const uint32_t saved = soc_irq_off();
    SAFE_ACCESS = SAFE_ACCESS_1;
    SAFE_ACCESS = SAFE_ACCESS_2;
    return saved;
}

static void safe_end(uint32_t saved) {
    SAFE_ACCESS = 0;
    soc_irq_restore(saved);
}

void soc_early_init(void) {
    PFIC_DISABLE(0) = 0xFFFFFFFFU;
    PFIC_DISABLE(1) = 0xFFFFFFFFU;
    SYSTICK_CONTROL = 0;
    SAFE_ACCESS = SAFE_ACCESS_1;
    SAFE_ACCESS = SAFE_ACCESS_2;
    CK32K_CONFIG |= CK32K_INTERNAL_ON; /* runs the watchdog */
    SAFE_ACCESS = SAFE_ACCESS_1;
    SAFE_ACCESS = SAFE_ACCESS_2;
    IWDG_RESET_ENABLE |= IWDG_RESET_ENABLE_ON;
    SAFE_ACCESS = 0;
    IWDG_KEY = IWDG_KEY_START;
    IWDG_KEY = IWDG_KEY_UNLOCK;
    /* If it stays protected, the watchdog keeps the 0.5 s it starts with. */
    for (uint32_t i = 0; i < WATCHDOG_POLLS && (IWDG_CONFIG & IWDG_PROTECTED) != 0U; i++) {
    }
    IWDG_CONFIG = WATCHDOG_DIVIDER << 12 | WATCHDOG_RELOAD;
    IWDG_KEY = IWDG_KEY_FEED;
}

/* Runs in RAM because it changes the flash's clock. Order and values as in the stock app: first the internal
 * oscillator, then the crystal, which USB needs. */
__attribute__((section(".ramcode.clock"), noinline)) static void clock_init(void) {
    SAFE_MODE |= SAFE_MODE_ROM_312M;
    SAFE_MODE &= ~SAFE_MODE_AUTO; /* the unlocking below then lasts until safe_end */
    const uint32_t saved = safe_begin();
    MISC_CONTROL |= MISC_CONTROL_START;
    PLL_CONFIG &= 0xDFU;
    CLK_POWER |= CLK_POWER_HSI | CLK_POWER_PLL;
    CLK_SYS_CONFIG = CLK_HSI_PLL_62_4M;
    FLASH_SCK &= 0xEFU;
    FLASH_CONFIG = 2;
    HSE_TUNE |= 3U; /* the most current, to start the crystal */
    CLK_POWER |= CLK_POWER_HSE;
    for (volatile uint32_t i = 0; i < 60000U; i++) { /* over 2.4 ms, more than it needs; loops of 3 clocks or more */
    }
    HSE_TUNE = (uint8_t)((HSE_TUNE & 0xFCU) | 1U);
    FLASH_CONFIG = 1; /* for 78 MHz */
    CLK_SYS_CONFIG = CLK_HSE_PLL_78M | 0xC0U;
    CLK_SYS_CONFIG = CLK_HSE_PLL_78M;
    SLEEP_POWER |= 0x40U;
    SAFE_MODE |= SAFE_MODE_AUTO;
    safe_end(saved);
}

static bool marked(uint32_t at) {
    return REG32(at) == RUNNING && REG32(at + 4U) == ~RUNNING;
}

void soc_mark_running(bool running) {
    REG32(RUN_MARK_A) = REG32(RUN_MARK_B) = running ? RUNNING : 0U;
    REG32(RUN_MARK_A + 4U) = REG32(RUN_MARK_B + 4U) = running ? ~RUNNING : 0U;
}

void soc_note_radio_failure(void) {
    radio_failed = true;
}

bool soc_radio_failed_before(void) {
    return radio_failed_before;
}

void soc_init(void) {
    flag_seen = (RESET_STATUS & RESET_CAUSE_MASK) == RESET_CAUSE_WATCHDOG;
    marker_seen = marked(RUN_MARK_A) || marked(RUN_MARK_B);
    soc_mark_running(true);
    radio_failed_before = RESET_KEEP == RADIO_FAILED;
}

void soc_start(void) {
    clock_init();
    PIN_CONFIG = (uint16_t)((PIN_CONFIG & ~PIN_CONFIG_USB_PU) | PIN_CONFIG_USB); /* the USB block works the pull-up */
    PFIC_CONTROL &= ~(PFIC_CONTROL_DEEP_SLEEP | PFIC_CONTROL_WAIT_IS_EVENT);
    SYSTICK_COUNT = 0;
    SYSTICK_LIMIT = SOC_CPU_HZ / 1000U - 1U;
    SYSTICK_STATUS = 0;
    SYSTICK_CONTROL = SYSTICK_RUN;
    PFIC_ENABLE(0) = 1UL << IRQ_SYSTICK;
}

bool soc_hung_by_flag(void) {
    return flag_seen;
}

bool soc_hung_by_marker(void) {
    return marker_seen;
}

bool soc_was_hung(void) {
    return flag_seen || marker_seen;
}

/* In RAM and with a reset of the flash first, as in the stock app. */
__attribute__((section(".ramcode.reset"), noinline)) void soc_reset(void) {
    soc_mark_running(false);
    RESET_KEEP = radio_failed ? RADIO_FAILED : 0U;
    const uint32_t before = soc_irq_off();
    const uint32_t status = FLASH_EEPROM_CMD(CMD_FLASH_RESET, 0, NULL, 0);
    (void)before;
    (void)status; /* the reset follows either way */
    for (;;) { /* takes effect within a few clocks; the watchdog is the backstop */
        SAFE_ACCESS = SAFE_ACCESS_1;
        SAFE_ACCESS = SAFE_ACCESS_2;
        RESET_CONTROL |= RESET_CONTROL_SOFT;
    }
}

void soc_watchdog_kick(void) {
    IWDG_KEY = IWDG_KEY_FEED;
}

void soc_sleep(uint32_t seen_ms) {
    if (SOC_SLEEPS == 0 || soc_was_hung()) return;
    /* A tick between the check and the sleep costs one more millisecond at worst. */
    if (millis == seen_ms) __asm__ volatile("wfi" ::: "memory");
}

uint32_t soc_millis(void) {
    return millis;
}

uint32_t soc_micros(void) {
    const uint32_t saved = soc_irq_off();
    uint32_t clocks = SYSTICK_COUNT;
    uint32_t ms = millis;
    if ((SYSTICK_STATUS & 1U) != 0U) { /* the tick is due but has not run yet */
        clocks = SYSTICK_COUNT;
        ms++;
    }
    soc_irq_restore(saved);
    return ms * 1000U + clocks / (SOC_CPU_HZ / 1000000U);
}

void soc_on_tick(void (*function)(void)) {
    tick_function = function;
}

uint32_t soc_irq_off(void) {
    uint32_t saved;
    __asm__ volatile("li %0, " IRQ_BITS "\n csrrc %0, 0x800, %0\n fence.i" : "=&r"(saved)::"memory");
    return saved & 0x88U;
}

void soc_irq_restore(uint32_t saved) {
    __asm__ volatile("csrs 0x800, %0" ::"r"(saved) : "memory");
}

void soc_delay_us(uint32_t us) {
    /* At least 2 clocks a pass: never shorter than asked. */
    uint32_t passes = us * (SOC_CPU_HZ / 2000000U) + 1U;
    __asm__ volatile("1: addi %0, %0, -1\n bnez %0, 1b" : "+r"(passes)::"memory");
}

void soc_delay_ms(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i++) soc_delay_us(1000);
}

void soc_enter_bootloader(void) {
    PFIC_DISABLE(0) = 0xFFFFFFFFU;
    PFIC_DISABLE(1) = 0xFFFFFFFFU;
    /* Nothing is left that could interrupt, so what was on before is of no use. */
    const uint32_t before = soc_irq_off();
    (void)before;
    SYSTICK_CONTROL = 0;
    SYSTICK_STATUS = 0;
    PFIC_CLEAR(0) = 0xFFFFFFFFU; /* nothing may be left pending for the bootloader */
    PFIC_CLEAR(1) = 0xFFFFFFFFU;
    RESET_KEEP = 0;
    soc_mark_running(false);
    soc_irq_restore(0x80);          /* as stock leaves it: still off, only the "before" bit is set */
    BOOT_REQUEST = BOOT_REQUEST_STAY;
    PIN_CONFIG = 0;
    USB_CONTROL = 0;
    soc_delay_ms(10);
    soc_watchdog_kick();
    __asm__ volatile("jr %0" ::"r"(0) : "memory");
    __builtin_unreachable();
}

void tick_handler(void) {
    SYSTICK_STATUS = 0;
    millis++;
    if (tick_function != NULL) tick_function();
}

void fault_handler(void) { /* let the watchdog reset the chip: the next start then sees a hang */
    for (;;) {
    }
}
