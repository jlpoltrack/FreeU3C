/* The adapter's saved data: one number, in the same part of the data flash that the pad uses. */
#ifndef DONGLE_STORE_H
#define DONGLE_STORE_H

#include <stdbool.h>
#include <stdint.h>

/* False if nothing is saved. */
bool dongle_store_load(uint32_t *value) __attribute__((warn_unused_result));

/* Reads it back. Refuses to erase anything that is not ours. */
bool dongle_store_save(uint32_t value) __attribute__((warn_unused_result));

#endif
