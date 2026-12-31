#include "switch_memory.h"

#include <stddef.h>

#define T_LO (SWITCH_STICK_TRAVEL & 0xFF)
#define T_MID ((SWITCH_STICK_TRAVEL >> 8) | ((SWITCH_STICK_TRAVEL & 0xF) << 4))
#define T_HI (SWITCH_STICK_TRAVEL >> 4)
#define C_LO (SWITCH_STICK_CENTRE & 0xFF)
#define C_MID ((SWITCH_STICK_CENTRE >> 8) | ((SWITCH_STICK_CENTRE & 0xF) << 4))
#define C_HI (SWITCH_STICK_CENTRE >> 4)

#define PART_MAX 25U
typedef struct {
    uint16_t address;
    uint8_t len;
    uint8_t data[PART_MAX];
} part_t;

static const part_t parts[] = {
    {0x6012, 2, {0x03, 0xA0}}, /* Pro Controller */
    {0x601B, 1, {0x01}},       /* colours are set */
    /* Motion: offset, then the raw value (minus the offset) at 4 g and at 936 degrees/s, per axis. Ours are
     * 16384 and 15335 = 936 * 16.384, so the host's scale matches our raw values. */
    {0x6020, 24, {0, 0, 0, 0, 0, 0, 0x00, 0x40, 0x00, 0x40, 0x00, 0x40, 0, 0, 0, 0, 0, 0, 0xE7, 0x3B, 0xE7, 0x3B, 0xE7, 0x3B}},
    /* Left stick: travel up, centre, travel down. Right stick: centre, down, up. Each a pair of 12-bit values. */
    {0x603D, 18, {T_LO, T_MID, T_HI, C_LO, C_MID, C_HI, T_LO, T_MID, T_HI,
                  C_LO, C_MID, C_HI, T_LO, T_MID, T_HI, T_LO, T_MID, T_HI}},
    {0x6050, 12, {0x32, 0x32, 0x32, 0xFF, 0xFF, 0xFF, 0x32, 0x32, 0x32, 0x32, 0x32, 0x32}}, /* grey body, white buttons */
    {0x6080, 6, {0x50, 0xFD, 0x00, 0x00, 0xC6, 0x0F}},                                       /* level position */
    /* Stick parameters, usual values from the notes above: they set the host's dead zone and range. */
    {0x6086, 18, {0x0F, 0x30, 0x61, 0x96, 0x30, 0xF3, 0xD4, 0x14, 0x54, 0x41, 0x15, 0x54, 0xC7, 0x79, 0x9C, 0x33, 0x36, 0x63}},
    {0x6098, 18, {0x0F, 0x30, 0x61, 0x96, 0x30, 0xF3, 0xD4, 0x14, 0x54, 0x41, 0x15, 0x54, 0xC7, 0x79, 0x9C, 0x33, 0x36, 0x63}},
};

void switch_memory_read(uint32_t address, uint8_t *out, uint32_t len) {
    for (uint32_t i = 0; i < len; i++) out[i] = 0xFF;
    for (uint32_t p = 0; p < sizeof(parts) / sizeof(parts[0]); p++) {
        for (uint32_t i = 0; i < parts[p].len; i++) {
            const uint32_t at = parts[p].address + i - address; /* huge if it is before the wanted range */
            if (at < len) out[at] = parts[p].data[i];
        }
    }
}
