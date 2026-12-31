/* The link between the pad and its adapter: what is in a packet, and on which channel it goes (docs/3c-plus.md).
 * The pad sends its whole state every millisecond and the adapter answers, so a lost packet needs no repeat. */
#ifndef AIR_H
#define AIR_H

#include <stdbool.h>
#include <stdint.h>

#include "mode.h"

#define AIR_SLOT_US 1000U
#define AIR_SLOTS 240U    /* then the slot numbers start again; a multiple of the channels */
#define AIR_CHANNELS 20U  /* each is used once in as many slots */
#define AIR_CALL_SIZE 30U /* from the pad: always the same length, so that the end of a packet tells the time */
#define AIR_ANSWER_SIZE 10U
#define AIR_PUBLIC_ID 0x8D3A96C5U /* pads and adapters that pair */

typedef struct {
    pad_mode_t mode;
    pad_state_t state; /* ms is not sent */
} air_input_t;

/* What the computer wants, from the adapter. */
typedef struct {
    bool awake; /* there is a computer, and it is on */
    bool lights_set;
    uint8_t player_lights;
    uint8_t outputs; /* pad_effects_t, but it wraps */
    uint8_t rumble_strong, rumble_weak;
    uint16_t rumble_ms;
} air_status_t;

/* Radios only recognise a packet well by an ID with enough changes in it. */
bool air_id_good(uint32_t id) __attribute__((warn_unused_result));
/* The next good one from there. */
uint32_t air_id_from(uint32_t random) __attribute__((warn_unused_result));

uint32_t air_channel(uint32_t id, uint32_t slot) __attribute__((warn_unused_result));

/* From the pad. A pair call has a number that the answer repeats. */
void air_put_input(uint8_t out[AIR_CALL_SIZE], uint32_t slot, const air_input_t *in);
void air_put_pair(uint8_t out[AIR_CALL_SIZE], uint32_t slot, uint32_t number);
bool air_get_input(const uint8_t *data, uint32_t len, uint32_t *slot, air_input_t *out) __attribute__((warn_unused_result));
bool air_get_pair(const uint8_t *data, uint32_t len, uint32_t *slot, uint32_t *number) __attribute__((warn_unused_result));

/* From the adapter. An offer has the ID of the new link. */
void air_put_status(uint8_t out[AIR_ANSWER_SIZE], const air_status_t *in);
void air_put_offer(uint8_t out[AIR_ANSWER_SIZE], uint32_t number, uint32_t id);
bool air_get_status(const uint8_t *data, uint32_t len, air_status_t *out) __attribute__((warn_unused_result));
bool air_get_offer(const uint8_t *data, uint32_t len, uint32_t *number, uint32_t *id) __attribute__((warn_unused_result));

#endif
