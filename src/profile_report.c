#include "profile_report.h"

#include <stddef.h>

#include "bytes.h"
#include "p10.h"
#include "pad_config.h"

#define ALL_BLOCKS ((1UL << PROFILE_BLOCKS) - 1U)
#define AT_DATA 8U

uint32_t profile_report_get(const profile_report_t *r, const profile_t *profiles, uint8_t *out, uint32_t size) {
    if (!P10_ASSERT(r != NULL && out != NULL && r->profile < PROFILE_COUNT && r->block < PROFILE_BLOCKS)) return 0;
    if (profiles == NULL || size < PROFILE_REPORT_SIZE) return 0;
    fill_bytes(out, 0, AT_DATA);
    out[0] = PROFILE_REPORT_ID;
    out[1] = r->result;
    out[2] = r->profile;
    out[3] = r->block;
    out[4] = (uint8_t)PROFILE_COUNT;
    copy_bytes(&out[AT_DATA], &((const uint8_t *)&profiles[r->profile])[(size_t)r->block * PROFILE_BLOCK], PROFILE_BLOCK);
    return PROFILE_REPORT_SIZE;
}

static bool commit(profile_report_t *r, profile_t *profiles, uint8_t target) {
    const bool good = r->blocks == ALL_BLOCKS && r->target == target && profile_valid(&r->collected);
    if (good) profiles[target] = r->collected;
    r->blocks = 0;
    r->result = (uint8_t)(good ? PROFILE_DONE : PROFILE_REFUSED);
    return good;
}

bool profile_report_set(profile_report_t *r, profile_t *profiles, const uint8_t *in, uint32_t len, bool *changed) {
    if (!P10_ASSERT(r != NULL && in != NULL && changed != NULL)) return false;
    if (profiles == NULL || len != PROFILE_REPORT_SIZE || in[0] != PROFILE_REPORT_ID) return false;
    const uint8_t profile = in[2];
    const uint8_t block = in[3];
    if (profile >= PROFILE_COUNT || block >= PROFILE_BLOCKS) return false;
    switch (in[1]) {
        case PROFILE_READ:
            r->profile = profile;
            r->block = block;
            return true;
        case PROFILE_WRITE:
            if (block == 0U) {
                r->blocks = 0;
                r->target = profile;
                r->result = PROFILE_IDLE;
            }
            if (profile != r->target) return false;
            copy_bytes(&((uint8_t *)&r->collected)[(size_t)block * PROFILE_BLOCK], &in[AT_DATA], PROFILE_BLOCK);
            r->blocks |= 1UL << block;
            return true;
        case PROFILE_COMMIT:
            if (!commit(r, profiles, profile)) return false;
            *changed = true;
            return true;
        default: return false;
    }
}
