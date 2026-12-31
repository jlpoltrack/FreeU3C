/* What the test images with a USB serial port share: main(), and a menu with a step per key. */
#ifndef CONSOLE_MENU_H
#define CONSOLE_MENU_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    char key;
    bool in_all; /* also run by the key x */
    const char *what;
    void (*run)(void);
} console_step_t;

/* Each image has its own. */
extern const console_step_t console_steps[];
extern const uint32_t console_step_count;

extern volatile uint32_t assert_count;

bool console_radio_ok(void) __attribute__((warn_unused_result));
void console_line(const char *name, uint32_t value);
void console_restart(void);
void console_boot(void);

#endif
