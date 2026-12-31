#include "soc_yc3121.h"

#include "yc3121.h"

#define HCLK_DIVIDER 6U /* 192 MHz / (6 + 2) = 24 MHz */
#define WDT_LOAD 27U    /* 2^27 clocks, as in the stock app: about 3 s */
#define RESET_TRIES 1000U /* a reset takes effect within a few clocks */

_Static_assert(192000000U / (HCLK_DIVIDER + 2U) == SOC_CPU_HZ, "clock divider and SOC_CPU_HZ disagree");

static volatile uint32_t millis;
static uint32_t reset_cause;

/* After a hang the watchdog stays off: we go straight to the bootloader, which doesn't feed it. */
static void start_watchdog(void) {
    if ((SYSCTRL_RST_TYPE & SYSCTRL_RST_TYPE_WDT) != 0U) return;
    SYSCTRL_CLK_CLS &= ~SYSCTRL_CLK_CLS_WDT;
    __asm__ volatile("nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop"); /* the datasheet wants 8 after a gate opens */
    SYSCTRL_RST_EN |= SYSCTRL_RST_EN_WDT;
    WDT_CONFIG = WDT_ENABLE | WDT_LOAD;
    soc_watchdog_kick();
}

void soc_early_init(void) {
    start_watchdog();
    SYST_CSR = 0;
    NVIC_ICER = NVIC_ALL;
    NVIC_ICPR = NVIC_ALL;
    SCB_ICSR = SCB_ICSR_PENDSTCLR;
    SYSCTRL_VECTOR_OWNER = SYSCTRL_VECTOR_APP;
}

void soc_init(void) {
    reset_cause = SYSCTRL_RST_TYPE;
    SYSCTRL_RST_TYPE &= ~SYSCTRL_RST_TYPE_WDT;
    SCB_SCR &= ~SCB_SCR_SLEEPDEEP; /* deep sleep would stop the clock that runs the watchdog */
    SYSCTRL_HCLK_CON = (SYSCTRL_HCLK_CON & ~SYSCTRL_HCLK_MASK) | HCLK_DIVIDER;
    SYST_RVR = SOC_CPU_HZ / 1000U - 1U;
    SYST_CVR = 0;
    SYST_CSR = SYST_CSR_RUN;
}

bool soc_was_hung(void) {
    return (reset_cause & SYSCTRL_RST_TYPE_WDT) != 0U;
}

uint32_t soc_reset_cause(bool now) {
    return now ? SYSCTRL_RST_TYPE : reset_cause;
}

/* The bootloader doesn't feed the watchdog. The stock app pauses it like this too. The next start turns it on again. */
static void pause_watchdog(void) {
    soc_watchdog_kick();
    SYSCTRL_CLK_CLS |= SYSCTRL_CLK_CLS_WDT;
    WDT_CONFIG &= ~WDT_ENABLE;
}

/* Seen once: a watchdog that ran on through this reset restarted the pad in boot mode, probably. So it is paused first, and only
 * back on if the reset doesn't come: on battery nothing else would end that. */
void soc_reset(void) {
    const uint32_t irq = soc_irq_off();
    (void)irq; /* they stay off */
    pause_watchdog();
    for (uint32_t i = 0; i < RESET_TRIES; i++) {
        SYSCTRL_RST_EN |= SYSCTRL_RST_EN_SOFT;
        SYSCTRL_RESET = SYSCTRL_RESET_VALUE;
    }
    start_watchdog();
    for (;;) { /* it resets the pad within about 3 s */
    }
}

void soc_watchdog_kick(void) {
    WDT_KICK = WDT_KICK_VALUE;
}

void soc_sleep(uint32_t seen_ms) {
    if (SOC_SLEEPS == 0 || soc_was_hung() || seen_ms < SOC_AWAKE_MS) return;
    /* With interrupts masked, one that arrives after the check still ends wfi, and runs at cpsie. */
    __asm__ volatile("cpsid i" ::: "memory");
    if (millis == seen_ms) __asm__ volatile("dsb\n wfi" ::: "memory");
    __asm__ volatile("cpsie i\n isb" ::: "memory");
}

uint32_t soc_millis(void) {
    return millis;
}

uint32_t soc_irq_off(void) {
    uint32_t saved;
    __asm__ volatile("mrs %0, primask\n cpsid i" : "=l"(saved)::"memory");
    return saved;
}

void soc_irq_restore(uint32_t saved) {
    __asm__ volatile("msr primask, %0" ::"l"(saved) : "memory");
}

void soc_delay_us(uint32_t us) {
    /* 4 clocks a pass, plus a little overhead: never shorter than asked. */
    uint32_t passes = us * (SOC_CPU_HZ / 4000000U) + 1U;
    __asm__ volatile("1: subs %0, #1\n bne 1b" : "+l"(passes)::"cc");
}

void soc_delay_ms(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i++) soc_delay_us(1000);
}

void soc_usb_off(void) {
    if ((SYSCTRL_CLK_CLS & SYSCTRL_CLK_CLS_USB) != 0U) return;
    NVIC_ICER = NVIC_USB;
    USB_CLEAR = USB_CLEAR_PROTOCOL;
    USB_CONFIG = 0;
    USB_STATUS = 0xFF;
    USB_EMPTY = 0xFF;
    USB_ADDR = 0;
    USB_STALL = 0;
    SYSCTRL_CLK_CLS |= SYSCTRL_CLK_CLS_USB;
}

void soc_enter_bootloader(bool radio_running) {
    __asm__ volatile("cpsid i" ::: "memory");
    NVIC_ICER = NVIC_ALL;
    SYST_CSR = 0;
    SYST_RVR = 0;
    SYST_CVR = 0;
    SCB_ICSR = SCB_ICSR_PENDSTCLR; /* nothing may be left pending for the bootloader */
    NVIC_ICPR = NVIC_ALL;
    REG32(0x2FFF0U) = 0x5A5AA5A5U; /* what the stock app leaves for the bootloader: probably "stay" */
    REG32(0x2FFF4U) = radio_running ? 0x20210624U : 0U;
    SYSCTRL_VECTOR_OWNER = SYSCTRL_VECTOR_BOOTLOADER;
    pause_watchdog(); /* should that fail, it resets the pad once, and the next start comes here without it */
    __asm__ volatile("cpsie i\n bx %0" ::"l"(0x01000201U) : "memory");
    __builtin_unreachable();
}

void tick_handler(void) {
    millis++;
}
