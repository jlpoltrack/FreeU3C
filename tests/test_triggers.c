/* Analog triggers and the profile's mapping. */
#include "check.h"
#include "triggers.h"

#define L PAD_BIT(PAD_ZL)
#define R PAD_BIT(PAD_ZR)

static profile_t p;
static pad_input_t in;

static bool gives(uint8_t left, uint8_t right, uint32_t held, uint32_t sent, uint8_t lt, uint8_t rt) {
    const uint8_t level[2] = {left, right};
    triggers_apply(&p, level, held, sent, &in);
    return in.lt == lt && in.rt == rt;
}

int main(void) {
    profile_default(&p);
    CHECK(triggers_buttons((const uint8_t[2]){29, 30}) == R && triggers_buttons((const uint8_t[2]){255, 0}) == L);
    CHECK(gives(0, 0, L, L, 255, 0));           /* a pad with plain buttons */
    CHECK(gives(10, 200, R, R, 10, 200));       /* analog, the left one below the button's limit */
    CHECK(gives(0, 0, PAD_BIT(PAD_L4), R, 0, 255)); /* another button mapped to it */
    CHECK(gives(0, 180, R, 0, 0, 0));           /* turbo, in its off phase */
    p.map[PAD_ZL] = PAD_BIT(PAD_A);
    CHECK(gives(20, 0, 0, 0, 0, 0) && gives(200, 0, L, PAD_BIT(PAD_A), 0, 0)); /* the trigger is another button now */
    CHECK(gives(200, 0, L, PAD_BIT(PAD_A) | L, 255, 0));
    p.shift_buttons = R;
    CHECK(gives(0, 20, 0, 0, 0, 0) && gives(0, 200, R, 0, 0, 0));
    CHECK(asserts_hit == 0);
    return check_result();
}
