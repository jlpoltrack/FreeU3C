/* What the lights show. Each pad has its own lights.c, as they have different lights. */
#ifndef LIGHTS_H
#define LIGHTS_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { LIGHT_OFF, LIGHT_ON, LIGHT_SLOW, LIGHT_FAST } light_t;

typedef struct {
    uint8_t player;    /* bits 0..3 */
    light_t link;     /* Status LED. On: connected, slow: calling the known host, fast: waiting to be paired */
    light_t function; /* Mapping LED */
    bool charging;
    bool battery_low;
} lights_t;

void lights_show(const lights_t *l, uint32_t now_ms);

#endif
