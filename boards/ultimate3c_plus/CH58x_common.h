/* Stands in for WCH's header of this name: only what TinyUSB's driver wants from it. */
#ifndef CH58X_COMMON_H
#define CH58X_COMMON_H

#include "ch585.h"

#define __IO volatile /* NOLINT(bugprone-reserved-identifier): WCH's name */
#define USB_IRQn IRQ_USB

static inline void PFIC_EnableIRQ(uint32_t n) {
    PFIC_ENABLE(n / 32U) = 1UL << (n % 32U);
}

static inline void PFIC_DisableIRQ(uint32_t n) {
    PFIC_DISABLE(n / 32U) = 1UL << (n % 32U);
    __asm__ volatile("fence.i" ::: "memory"); /* it is off from here on */
}

#endif
