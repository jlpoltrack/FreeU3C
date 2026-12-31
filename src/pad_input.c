#include "pad_input.h"

uint32_t pad_hat(uint32_t buttons) {
    static const uint8_t hat[3][3] = {{7, 0, 1}, {6, PAD_HAT_NONE, 2}, {5, 4, 3}};
    uint32_t row = 1;
    uint32_t col = 1;
    if ((buttons & PAD_BIT(PAD_UP)) != 0U) row--;
    if ((buttons & PAD_BIT(PAD_DOWN)) != 0U) row++;
    if ((buttons & PAD_BIT(PAD_LEFT)) != 0U) col--;
    if ((buttons & PAD_BIT(PAD_RIGHT)) != 0U) col++;
    return hat[row][col];
}
