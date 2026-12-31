#include "chacha.h"

static uint32_t rotated(uint32_t v, uint32_t by) {
    return v << by | v >> (32U - by);
}

static void quarter_round(uint32_t *x, const uint8_t at[4]) {
    uint32_t a = x[at[0]], b = x[at[1]], c = x[at[2]], d = x[at[3]];
    a += b;
    d = rotated(d ^ a, 16);
    c += d;
    b = rotated(b ^ c, 12);
    a += b;
    d = rotated(d ^ a, 8);
    c += d;
    b = rotated(b ^ c, 7);
    x[at[0]] = a;
    x[at[1]] = b;
    x[at[2]] = c;
    x[at[3]] = d;
}

void chacha_block(const uint32_t in[16], uint32_t out[16]) {
    static const uint8_t at[8][4] = {{0, 4, 8, 12},  {1, 5, 9, 13},  {2, 6, 10, 14}, {3, 7, 11, 15},
                                     {0, 5, 10, 15}, {1, 6, 11, 12}, {2, 7, 8, 13},  {3, 4, 9, 14}};
    for (uint32_t i = 0; i < 16U; i++) out[i] = in[i];
    for (uint32_t i = 0; i < 80U; i++) quarter_round(out, at[i % 8U]);
    for (uint32_t i = 0; i < 16U; i++) out[i] += in[i];
}
