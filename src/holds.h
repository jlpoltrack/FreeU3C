/* Button combinations that the pad itself acts on, by how long they are held. */
#ifndef HOLDS_H
#define HOLDS_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t since_ms;
    bool held, fired;
} hold_t;

/* True once, when all of combo has been held for ms. Release and hold again for the next one. */
bool hold_due(hold_t *h, uint32_t buttons, uint32_t combo, uint32_t ms, uint32_t now_ms) __attribute__((warn_unused_result));

#endif
