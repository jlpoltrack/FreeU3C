/* The few parts of a Switch controller's flash that hosts read: colours and calibration. */
#ifndef SWITCH_MEMORY_H
#define SWITCH_MEMORY_H

#include <stdint.h>

#define SWITCH_STICK_CENTRE 2048
#define SWITCH_STICK_TRAVEL 1536 /* from the centre to each side, in 12-bit units */

/* Bytes we have no value for read as 0xFF, like blank flash. */
void switch_memory_read(uint32_t address, uint8_t *out, uint32_t len);

#endif
