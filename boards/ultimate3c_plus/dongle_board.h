/* The adapter's hardware: one light and no button. So whatever goes wrong must lead to the bootloader by itself. */
#ifndef DONGLE_BOARD_H
#define DONGLE_BOARD_H

#include <stdbool.h>

/* First call in main. After a hang: straight to the bootloader. True for the test image: tells it instead. */
bool dongle_board_start(bool test) __attribute__((warn_unused_result));

void dongle_light(bool on);

#endif
