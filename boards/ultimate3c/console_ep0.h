/* Test of control data over USB: three feature reports with a known pattern, and a trace of the interrupts. */
#ifndef CONSOLE_EP0_H
#define CONSOLE_EP0_H

/* Prints the counts and the trace since the last call, then starts anew. */
void ep0_show(void);

/* Makes every USB interrupt late by 0, 40, 60 or 100 us in turn. */
void ep0_late(void);

/* The four ways to refuse a request in turn, see usb_trace.h. */
void ep0_refuse(void);

/* Trace on or off: without it the interrupt takes its normal time. The counts go on. */
void ep0_trace(void);

/* Input reports on or off, one per millisecond, as from the gamepad. */
void ep0_stream(void);

/* Call with every pass. */
void ep0_poll(void);

#endif
