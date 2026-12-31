/* YC3121 registers used so far. Sources and known datasheet mistakes: docs/yc3121.md. */
#ifndef YC3121_H
#define YC3121_H

#include <stdint.h>

#define REG8(address) (*(volatile uint8_t *)(address))
#define REG16(address) (*(volatile uint16_t *)(address))
#define REG32(address) (*(volatile uint32_t *)(address))

#define WDT_CONFIG REG32(0xF0000U) /* once enabled, only a reset disables it */
#define WDT_KICK REG32(0xF0008U)
#define WDT_KICK_VALUE 0x5937U
#define WDT_ENABLE 0x40U

#define SYSCTRL_VECTOR_OWNER REG32(0xF8564U) /* undocumented: the bootloader forwards interrupts unless 2 */
#define SYSCTRL_VECTOR_APP 1U
#define SYSCTRL_VECTOR_BOOTLOADER 2U
#define SYSCTRL_HCLK_CON REG32(0xF8560U) /* bits 3:0 = n: CPU clock is 192 MHz / (n + 2) */
#define SYSCTRL_HCLK_MASK 0xFU
#define SYSCTRL_CLK_CLS REG32(0xF856CU) /* 1 = that clock is off */
#define SYSCTRL_CLK_CLS_WDT 0x20U
#define SYSCTRL_CLK_CLS_USB 0x40U
#define SYSCTRL_CLK_CLS_BT 0x2000U
#define SYSCTRL_USB_CLOCK_RADIO 0x800U /* in SYSCTRL_HCLK_CON: USB clock from the radio core's PLL */
#define SYSCTRL_RST_EN REG32(0xF8574U)
#define SYSCTRL_RST_EN_SOFT 0x1U
#define SYSCTRL_RST_EN_WDT 0x2U
#define SYSCTRL_RST_TYPE REG32(0xF8578U) /* causes since last cleared by software */
#define SYSCTRL_RST_TYPE_WDT 0x2U
#define SYSCTRL_RESET REG32(0xF857CU)
#define SYSCTRL_RESET_VALUE 0x55U

#define GPIO_CONFIG(pin) REG8(0xF8700U + (uint32_t)(pin)) /* pin = 16 * port + number, A = 0 */
#define GPIO_INPUT 0x00U
#define GPIO_INPUT_PULL_UP 0x40U
#define GPIO_ANALOG 0xC0U
#define GPIO_PWM(n) (0x10U + (n)) /* output of timer n */
#define GPIO_OUTPUT_LOW 0x3EU
#define GPIO_OUTPUT_HIGH 0x3FU
#define GPIO_IN(port) REG16(0xF873CU + 2U * (uint32_t)(port))
#define PIN_A(n) (n)
#define PIN_B(n) (16U + (n))
#define PIN_C(n) (32U + (n))

/* Timers as PWM: the output repeats high counts, then low counts. */
#define TIM_HIGH(n) REG32(0xF0C00U + 8U * (uint32_t)(n))
#define TIM_LOW(n) REG32(0xF0C04U + 8U * (uint32_t)(n))
#define TIM_CTRL REG32(0xF0C48U) /* 4 bits per timer */
#define TIM_CTRL_ENABLE 1U
#define TIM_CTRL_ALL 0xFU

/* ADC; it needs the radio core running. */
#define ADC_CTRL0 REG8(0xC8970U)
#define ADC_CTRL1 REG8(0xC8971U)
#define ADC_CTRL2 REG8(0xC8972U)
#define ADC_CTRL3 REG8(0xC8973U)
#define ADC_VALUE REG16(0xF850EU)
#define ADC_VALUE_MASK 0x7FEU

/* Radio core. */
#define RADIO_WINDOW 0xC0000U
#define WAKEUP_BT REG8(0xF853CU)
#define BT_POWER_WRITE REG8(0xC8005U)
#define BT_RESET REG8(0xC8010U)
#define BT_UCODE_HI REG8(0xC8022U)
#define BT_UCODE_CTRL REG8(0xC8023U)
#define BT_UCODE_LO REG8(0xC8024U)
#define BT_UCODE_DATA 0xC8025U
#define BT_CONFIG REG8(0xC8043U)
#define BT_CONFIG_EVENT 0x80U
#define BT_POWER_DATA(byte) REG8(0xC804CU + (uint32_t)(byte))
#define BT_CLKPLL_EN REG8(0xC8905U)
#define RADIO_HOLD REG8(0xC4FEFU)

/* DMA channels: 0 is the flash controller's, 6 can write to the radio core. */
#define DMA_SRC(n) REG32(0xF8800U + 0x100U * (uint32_t)(n))
#define DMA_DEST(n) REG32(0xF8804U + 0x100U * (uint32_t)(n))
#define DMA_LEN(n) REG32(0xF8808U + 0x100U * (uint32_t)(n))
#define DMA_CONFIG(n) REG8(0xF880CU + 0x100U * (uint32_t)(n))
#define DMA_START(n) REG8(0xF880FU + 0x100U * (uint32_t)(n))
#define DMA_STATUS(n) REG32(0xF8810U + 0x100U * (uint32_t)(n))
/* The I2C block is DMA channel 5 (docs/firmware.md, "Motion sensor's bus"). */
#define DMA_I2C 5U
#define I2C_TIMING REG32(0xF8D1CU)
#define I2C_CTRL REG32(0xF8D20U)
#define I2C_CTRL_READ 0x01000000U /* a second start before the last byte sent */
#define DMA_START_GO 0x80U
#define DMA_START_RESET 0x20U
#define DMA_STATUS_DONE 0x1U
#define DMA_FIXED_DEST 0x8U
#define QSPI_CTRL REG32(0xF881CU)

/* USB device block. Status bits are cleared by writing 1. */
#define USB_CONFIG REG8(0xF6000U)
#define USB_CONFIG_ON 0x3CU
#define USB_CONFIG_RESUME 0xC0U /* wake the host; both bits as on the sister chip */
#define USB_MASK(n) REG8(0xF6001U + (uint32_t)(n)) /* 1 = no interrupt */
#define USB_ADDR REG8(0xF6004U)
#define USB_ADDR_ONLY 0x80U
#define USB_TRG REG8(0xF6010U)
#define USB_STALL REG8(0xF6011U)
#define USB_CLEAR REG8(0xF6012U)
#define USB_CLEAR_PROTOCOL 0x40U
#define USB_FIFO(ep) REG8(0xF6018U + (uint32_t)(ep))
#define USB_LENGTH(ep) REG8(0xF6020U + (uint32_t)(ep))
#define USB_STATUS REG8(0xF6026U)
#define USB_STATUS_SETUP 0x10U
#define USB_STATUS_NAK 0x40U
#define USB_STATUS_RESET 0x80U
#define USB_EMPTY REG8(0xF6027U)
#define USB_FULL REG8(0xF6028U)
#define USB_FRAME_LO REG8(0xF6029U) /* undocumented: counts frames */
#define USB_FRAME_HI REG8(0xF602AU)

#define SYST_CSR REG32(0xE000E010U)
#define SYST_RVR REG32(0xE000E014U)
#define SYST_CVR REG32(0xE000E018U)
#define SYST_CSR_RUN 0x7U /* CPU clock, interrupt, enable */

#define NVIC_ISER REG32(0xE000E100U)
#define NVIC_ICER REG32(0xE000E180U)
#define NVIC_ICPR REG32(0xE000E280U)
#define NVIC_ALL 0xFFFFFFFFU
#define NVIC_USB 0x1U
#define SCB_ICSR REG32(0xE000ED04U)
#define SCB_ICSR_PENDSTCLR 0x02000000U
#define SCB_SCR REG32(0xE000ED10U)
#define SCB_SCR_SLEEPDEEP 0x4U

#endif
