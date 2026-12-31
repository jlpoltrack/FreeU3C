/* A USB serial port for test images: 1209:0002. Text from before a program opens the port is kept for it. */
#ifndef USB_CONSOLE_H
#define USB_CONSOLE_H

#include <stdbool.h>
#include <stdint.h>

/* Size of the descriptor of the test reports, in console_ep0.c. */
#define CONSOLE_REPORT_SIZE 47U

/* Call radio_start first. */
bool console_start(void) __attribute__((warn_unused_result));

/* Feeds the watchdog and runs USB. Call it all the time. */
void console_poll(void);
void console_wait(uint32_t ms);

/* The computer has set the pad up / a program has the port open. */
bool console_ready(void) __attribute__((warn_unused_result));
bool console_open(void) __attribute__((warn_unused_result));

/* The next key sent by the computer, or 0. */
char console_key(void) __attribute__((warn_unused_result));

void console_text(const char *text);
void console_number(uint32_t value);
void console_hex(uint32_t value, uint32_t digits);

/* Everything still in RAM, then waits until it has gone. */
void console_show_log(void);

/* Returns once all text has gone to the computer, or after half a second. */
void console_flush(void);

#endif
