/* The two grip motors. Each pad has its own rumble.c. */
#ifndef RUMBLE_H
#define RUMBLE_H

#include <stdint.h>

/* 0 = off, 255 = full. Cheap to call with unchanged values. */
void rumble_set(uint8_t strong, uint8_t weak);

#endif
