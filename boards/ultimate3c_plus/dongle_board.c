#include "dongle_board.h"

#include "ch585.h"
#include "soc_ch585.h"

#define LIGHT (1UL << 12) /* PA12, high = on, as in the stock app */

void dongle_light(bool on) {
    if (on) GPIO_SET(0) = LIGHT;
    else GPIO_CLEAR(0) = LIGHT;
}

bool dongle_board_start(bool test) {
    soc_init();
    dongle_light(false);
    GPIO_DIR(0) |= LIGHT;
    const bool hung = soc_was_hung();
    if (hung && !test) soc_enter_bootloader();
    soc_start();
    soc_irq_restore(0x88);
    return hung;
}
