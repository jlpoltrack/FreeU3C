/* Registers of the WCH CH585 that this pad uses. Names and meanings: the CH585 datasheet and WCH's CH585SFR.h. */
#ifndef CH585_H
#define CH585_H

#include <stdint.h>

#define REG8(a) (*(volatile uint8_t *)(uintptr_t)(a))
#define REG16(a) (*(volatile uint16_t *)(uintptr_t)(a))
#define REG32(a) (*(volatile uint32_t *)(uintptr_t)(a))

/* Watchdog that nothing but a reset can stop. */
#define IWDG_KEY REG32(0x40001000U)
#define IWDG_KEY_START 0xCCCCU
#define IWDG_KEY_UNLOCK 0x5555U
#define IWDG_KEY_FEED 0xAAAAU
#define IWDG_CONFIG REG32(0x40001004U) /* bits 0-11: reload value, 12-14: clock divider */
#define IWDG_PROTECTED 0x40000000U     /* writes have no effect */
#define IWDG_RESET_ENABLE REG8(0x40001013U)
#define IWDG_RESET_ENABLE_ON 0x10U

/* Protected registers only take writes for a few clocks after the two signature bytes. */
#define SAFE_ACCESS REG8(0x40001040U)
#define SAFE_ACCESS_1 0x57U
#define SAFE_ACCESS_2 0xA8U

#define CLK_SYS_CONFIG REG16(0x40001008U)
#define CLK_HSI_PLL_62_4M 0x0145U /* internal 16 MHz oscillator, 312 MHz / 5 */
#define CLK_HSE_PLL_78M 0x0344U   /* 32 MHz crystal, 312 MHz / 4 */
#define CLK_POWER REG8(0x4000100AU)
#define CLK_POWER_HSI 0x02U
#define CLK_POWER_HSE 0x04U
#define CLK_POWER_PLL 0x10U
#define SLEEP_POWER REG8(0x4000100FU)
#define SAFE_MODE REG32(0x40001010U)
#define SAFE_MODE_AUTO 0x01U
#define SAFE_MODE_ROM_312M 0x10U
#define CK32K_CONFIG REG8(0x4000102FU)
#define CK32K_INTERNAL_ON 0x02U
#define MISC_CONTROL REG32(0x40001048U)
#define MISC_CONTROL_START 0x06000005U /* WCH's start-up code sets these; undocumented */
#define PLL_CONFIG REG8(0x4000104BU)
#define HSE_TUNE REG8(0x4000104EU)
#define FLASH_SCK REG8(0x40001805U)
#define FLASH_CONFIG REG8(0x40001807U)

#define RESET_STATUS REG8(0x40001044U)
#define RESET_CAUSE_MASK 0x07U
#define RESET_CAUSE_WATCHDOG 0x02U
#define RESET_CONTROL REG8(0x40001046U)
#define RESET_CONTROL_SOFT 0x01U
#define RESET_KEEP REG8(0x40001047U) /* a byte that lives through every reset but power-on */

/* GPIO: port 0 = PA, 1 = PB. */
#define GPIO_PORT(p) (0x400010A0U + 0x20U * (uint32_t)(p))
#define GPIO_DIR(p) REG32(GPIO_PORT(p))        /* 1 = output */
#define GPIO_IN(p) REG32(GPIO_PORT(p) + 0x04U)
#define GPIO_OUT(p) REG32(GPIO_PORT(p) + 0x08U)
#define GPIO_CLEAR(p) REG32(GPIO_PORT(p) + 0x0CU)
#define GPIO_PULL_UP(p) REG32(GPIO_PORT(p) + 0x10U)
#define GPIO_DOWN_DRIVE(p) REG32(GPIO_PORT(p) + 0x14U) /* input: pull-down, output: 20 mA instead of 5 */
#define GPIO_SET(p) REG32(GPIO_PORT(p) + 0x18U)
#define PIN_ALTERNATE REG16(0x40001018U)
#define PIN_ALTERNATE_PWM 0x0400U /* PWM7-9 on PB1-PB3 instead of PB4, PB6, PB7 */
#define PIN_CONFIG REG16(0x4000101AU)
#define PIN_CONFIG_USB 0x0080U    /* USB on PB10 and PB11 */
#define PIN_CONFIG_USB_PU 0x0040U /* its pull-up on, whatever the USB block says */

#define ADC_CHANNEL REG8(0x40001058U)
#define ADC_CONFIG REG8(0x40001059U)
#define ADC_CONFIG_ON 0x63U /* on, buffered, 0 to 2.1 V, 8 MHz clock: as in the stock app */
#define ADC_CONVERT REG8(0x4000105AU)
#define ADC_CONVERT_START 0x01U
#define ADC_CONVERT_SLOW 0x30U /* the longest sampling time */
#define ADC_CONVERT_BUSY 0x80U
#define ADC_DATA REG16(0x4000105CU)
#define ADC_DATA_MASK 0x0FFFU

#define PWM_ENABLE REG8(0x40005000U) /* bit n = PWM(4 + n) */
#define PWM_POLARITY REG8(0x40005001U)
#define PWM_CONFIG REG8(0x40005002U)
#define PWM_CONFIG_16BIT 0x0CU
#define PWM_DIVIDER REG8(0x40005003U)
#define PWM_6 REG16(0x40005008U)
#define PWM_7 REG16(0x4000500AU)
#define PWM_8 REG16(0x40005010U)
#define PWM_9 REG16(0x40005012U)
#define PWM_CYCLE REG32(0x40005014U)

#define USB_CONTROL REG32(0x40008000U)
#define USB_PORT REG8(0x40008001U)
#define USB_PORT_LOW_SPEED 0x04U /* pulls the other data line up: to a host at full speed, the wake-up signal */

/* Interrupt controller (PFIC) and SysTick of the QingKe V3 core. */
#define PFIC_ENABLE(n) REG32(0xE000E100U + 4U * (n))
#define PFIC_DISABLE(n) REG32(0xE000E180U + 4U * (n))
#define PFIC_CLEAR(n) REG32(0xE000E280U + 4U * (n))
#define PFIC_PRIORITY(irq) REG8(0xE000E400U + (irq))
#define PFIC_PRIORITY_LOWEST 0xF0U
#define PFIC_CONTROL REG32(0xE000ED10U)
#define PFIC_CONTROL_DEEP_SLEEP 0x04U
#define PFIC_CONTROL_WAIT_IS_EVENT 0x08U
#define SYSTICK_CONTROL REG32(0xE000F000U)
#define SYSTICK_RUN 0x0FU /* on, interrupt, system clock, starts again at the limit */
#define SYSTICK_STATUS REG32(0xE000F004U)
#define SYSTICK_COUNT REG32(0xE000F008U)
#define SYSTICK_LIMIT REG32(0xE000F010U)
#define IRQ_SYSTICK 12U
#define IRQ_BLE 20U
#define IRQ_BLE_LINK 21U
#define IRQ_USB 22U

#endif
