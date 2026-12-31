/* Saved data in two flash sectors, written in turn, so a power cut during a save loses only that save. */
#ifndef STORE_H
#define STORE_H

#include <stdbool.h>
#include <stdint.h>

#include "bt.h"
#include "mode.h"
#include "profile.h"
#include "settings.h"

#define DEVICE_COUNT 4U /* hosts to choose from with the D-pad: up, right, down, left */

/* The large part, saved in pages of its own. */
typedef struct {
    profile_t profiles[PROFILE_COUNT];
    uint8_t pairing[DEVICE_COUNT][MODE_COUNT][BT_PAIRING_SIZE]; /* blank = none */
} saved_pages_t;

typedef struct {
    settings_t settings;
    uint8_t device;                    /* used last, from 0 */
    uint8_t device_mode[DEVICE_COUNT]; /* pad_mode_t used last with each */
    uint8_t mode_profile[MODE_COUNT]; /* used last in each mode; counts only with settings.profile_per_mode */
    bool stick_cal_valid;
    uint16_t stick_cal[4][3]; /* left X, left Y, right X, right Y: min, centre, max */
    uint8_t adapter[BT_PAIRING_SIZE]; /* the pairing with the pad's 2.4 GHz adapter; blank = none */
    saved_pages_t pages;
} saved_t;

/* False if there is nothing valid; *out then holds the defaults. If the flash can't be read, store_save refuses until a load works:
 * else those defaults would replace what is there. */
bool store_load(saved_t *out) __attribute__((warn_unused_result));

/* Takes about 0.1 s with interrupts off. Refuses to erase a sector that holds anything but our own data. */
bool store_save(const saved_t *in) __attribute__((warn_unused_result));

#endif
