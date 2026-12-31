/* Reads and writes profiles in blocks, over one HID feature report. web/profile.js is the other end.
 * Set: ID, command, profile, block, 4 zeros, 48 bytes.  Get: the same with the result as command, and the number of profiles
 * in place of the first zero. */
#ifndef PROFILE_REPORT_H
#define PROFILE_REPORT_H

#include <stdbool.h>
#include <stdint.h>

#include "profile.h"

#define PROFILE_REPORT_ID 4U
#define PROFILE_BLOCK 48U
#define PROFILE_BLOCKS (PROFILE_SIZE / PROFILE_BLOCK)
#define PROFILE_REPORT_SIZE (8U + PROFILE_BLOCK)
_Static_assert(PROFILE_BLOCKS * PROFILE_BLOCK == PROFILE_SIZE, "whole blocks only");

typedef enum {
    PROFILE_READ = 1, /* choose the block that Get returns */
    PROFILE_WRITE,    /* collect one block; block 0 starts afresh */
    PROFILE_COMMIT,   /* use the collected profile, if it is complete and valid */
} profile_command_t;

typedef enum { PROFILE_IDLE, PROFILE_DONE, PROFILE_REFUSED } profile_result_t; /* of the last commit */

typedef struct {
    profile_t collected;
    uint32_t blocks; /* bit per block received */
    uint8_t target;  /* profile being written */
    uint8_t profile, block; /* what Get returns */
    uint8_t result;  /* profile_result_t */
} profile_report_t;

/* profiles: PROFILE_COUNT of them, or NULL. */
uint32_t profile_report_get(const profile_report_t *r, const profile_t *profiles, uint8_t *out, uint32_t size)
    __attribute__((warn_unused_result));

/* False for a bad report. *changed becomes true if a profile was replaced. */
bool profile_report_set(profile_report_t *r, profile_t *profiles, const uint8_t *in, uint32_t len, bool *changed)
    __attribute__((warn_unused_result));

#endif
