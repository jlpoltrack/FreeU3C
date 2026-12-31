/* What the USB block shows during each interrupt for endpoint 0. Only in the console image; elsewhere all of this is empty. */
#ifndef USB_TRACE_H
#define USB_TRACE_H

#include <stdint.h>

typedef struct {
    uint32_t ms;
    uint16_t ticks;                      /* SysTick counts down */
    uint8_t status, empty, full;         /* at the start of the interrupt, but after the 8 bytes of a request are read */
    uint8_t length;                      /* before they are read, or without a request now */
    uint8_t length_after, length_end;
    uint8_t status_end;
    uint8_t taken;                       /* bytes taken as data, 255 = none */
    uint8_t setup[4];                    /* bytes 0, 1, 6 and 7 of a request */
} trace_t;

/* Ways to refuse a request, to be compared on the pad. Both bits can be set. */
#define REFUSE_NO_TRIGGER 1U  /* only the stall, not the trigger that stock writes after it: that may send an empty packet, a "yes" */
#define REFUSE_STALL_FIRST 2U /* the stall before the FIFO is emptied, or a repeat of the data may still be taken */

#ifdef USB_TRACE
uint32_t refuse_way(void);
void trace_begin(void); /* also makes the interrupt late, if asked */
void trace_setup(const uint8_t *setup, uint32_t len);
void trace_registers(uint32_t status, uint32_t empty);
void trace_taken(uint32_t len);
void trace_end(void);
#else
static inline uint32_t refuse_way(void) { return 0; }
static inline void trace_begin(void) {}
static inline void trace_setup(const uint8_t *setup, uint32_t len) {
    (void)setup;
    (void)len;
}
static inline void trace_registers(uint32_t status, uint32_t empty) {
    (void)status;
    (void)empty;
}
static inline void trace_taken(uint32_t len) {
    (void)len;
}
static inline void trace_end(void) {}
#endif

#endif
