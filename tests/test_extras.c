/* Turbo and back-button mapping. */
#include <stddef.h>

#include "check.h"
#include "extras.h"
#include "pad_input.h"

#define A PAD_BIT(PAD_A)
#define B PAD_BIT(PAD_B)
#define L4 PAD_BIT(PAD_L4)
#define PR PAD_BIT(PAD_PR)
#define STAR PAD_BIT(PAD_STAR)
#define UP PAD_BIT(PAD_UP)

static extras_t e;
static profile_t p;
static uint32_t now = 0xFFFFFF00U; /* the clock wraps during the tests */

static uint32_t step(uint32_t buttons) { return extras_update(&e, &p, buttons, now++); }

/* Hold the buttons, press Star some times, let go. From the first press on nothing may reach the host. */
static void set_up(uint32_t buttons, uint32_t presses) {
    (void)step(buttons);
    for (uint32_t i = 0; i < presses; i++) CHECK(step(buttons | STAR) == 0 && step(buttons) == 0);
    (void)step(0); /* automatic turbo starts here */
}

static uint32_t count_presses(uint32_t held, uint32_t bit, uint32_t ms) {
    uint32_t presses = 0, before = 0;
    for (uint32_t i = 0; i < ms; i++) {
        const uint32_t out = step(held) & bit;
        presses += out != 0 && before == 0;
        before = out;
    }
    return presses;
}

static void test_plain(void) {
    profile_default(&p);
    extras_start(&e, &p);
    CHECK(step(A | L4 | UP) == (A | L4 | UP) && step(PAD_BIT(PAD_PAIR) | B) == B && step(STAR) == 0);
    CHECK(step(0) == 0 && !e.map_changed && e.turbo == 0);
}

static void test_map(void) {
    set_up(L4 | A | UP, 1);
    CHECK(e.map_changed && step(L4) == (A | UP) && e.in_use && step(L4 | PR) == (A | UP | PR));
    CHECK(step(PR) == PR && !e.in_use);
    e.map_changed = false;
    CHECK(step(L4 | PR | B) != 0 && step(L4 | PR | B | STAR) != 0 && step(0) == 0); /* two back buttons: ignored */
    CHECK(!e.map_changed && step(PR) == PR && step(0) == 0);
    set_up(PR | PAD_BIT(PAD_HOME), 1); /* Home can't be mapped */
    CHECK(step(PR) == PR && step(0) == 0);
    set_up(L4, 1);
    CHECK(e.map_changed && step(L4) == L4 && step(0) == 0);
}

static void test_turbo(void) {
    set_up(A, 1);
    CHECK(count_presses(A, A, 600) == 10 && step(0) == 0 && step(A | B) == (A | B) && e.in_use);
    CHECK(count_presses(B, B, 600) == 1 && step(0) == 0 && !e.in_use);
    set_up(L4 | A, 1); /* a mapped back button gets the turbo of its target */
    CHECK(count_presses(L4, A, 600) == 10 && step(0) == 0);
    set_up(L4, 1);
    set_up(A, 1);
    CHECK(count_presses(A, A, 600) == 1 && step(0) == 0);
    set_up(A, 2); /* automatic: runs until the button is held */
    CHECK(count_presses(0, A, 599) == 10 && count_presses(A, A, 100) == 0);
    set_up(A, 1);
    CHECK(count_presses(0, A, 100) == 0 && !e.firing && step(A) == A && step(0) == 0);
    set_up(A, 3);
    CHECK(e.turbo == 0 && e.automatic == 0);
    set_up(A, 2);
    extras_start(&e, &p); /* as after a disconnect */
    CHECK(step(0) == 0 && !e.firing);
    CHECK(step(UP) == UP && step(UP | STAR) == UP && step(PAD_BIT(PAD_HOME) | STAR) == PAD_BIT(PAD_HOME));
    CHECK(step(0) == 0 && e.turbo == 0 && e.automatic == 0);
}

static void test_turbo_on_mapped(void) {
    p.map[PAD_A] = B;
    set_up(A, 1);
    CHECK(e.turbo == B && count_presses(A, B, 600) == 10 && step(0) == 0);
    set_up(A, 1);
    CHECK(e.turbo == 0);
    p.map[PAD_A] = 0;
}

static void test_profile(void) {
    p.turbo = A;
    p.map[PAD_X] = PROFILE_NOTHING;
    p.map[PAD_Y] = A;
    p.macro[3].steps = 2;
    p.step[3][0] = B | 5U << 22;
    p.step[3][1] = UP | 5U << 22;
    CHECK(profile_valid(&p) && step(A) == A);
    extras_start(&e, &p); /* a button that is held stays silent */
    CHECK(step(A) == 0 && step(0) == 0);
    CHECK(count_presses(PAD_BIT(PAD_Y), A, 600) == 10 && step(PAD_BIT(PAD_X)) == 0 && !e.in_use);
    CHECK(step(PR | L4) == (B | L4) && e.in_use && count_presses(0, B, 49) == 1 && step(L4) == (UP | L4));
    CHECK(count_presses(0, B, 200) == 0 && !e.in_use);
    set_up(PR | B, 1); /* mapping on the pad replaces the macro */
    CHECK(e.map_changed && p.macro[3].steps == 0 && p.step[3][1] == 0 && profile_valid(&p) && step(PR) == B && step(0) == 0);
    set_up(PAD_BIT(PAD_LEFT), 1);
    CHECK(e.profile_step == -1);
    set_up(PAD_BIT(PAD_RIGHT), 1);
    CHECK(e.profile_step == 1 && step(PAD_BIT(PAD_RIGHT)) == PAD_BIT(PAD_RIGHT) && step(0) == 0);
}

static void test_shift(void) {
    const uint32_t pl = PAD_BIT(PAD_PL), x = PAD_BIT(PAD_X), right = PAD_BIT(PAD_RIGHT);
    profile_default(&p);
    p.shift_buttons = pl;
    p.shift_map[PAD_A] = UP;
    p.shift_map[PAD_X] = PROFILE_NOTHING;
    p.shift_map[PAD_L4] = B;
    p.macro[0].steps = 1;
    p.step[0][0] = right | 5U << 22;
    CHECK(profile_valid(&p) && step(0) == 0);
    extras_start(&e, &p);
    CHECK(step(pl) == 0 && !e.in_use && step(pl | A) == UP && e.in_use && step(pl | A | B) == (UP | B) && step(pl | x) == 0);
    CHECK(step(0) == 0 && step(pl) == 0 && step(pl | A) == UP && step(A) == UP); /* keeps its layer until let go */
    CHECK(step(0) == 0 && step(A) == A && step(A | pl) == A && step(0) == 0);
    CHECK(step(pl) == 0 && count_presses(pl | L4, B, 100) == 1 && count_presses(0, right, 100) == 0); /* not the macro */
    CHECK(count_presses(L4, right, 100) == 1 && step(0) == 0);
    e.map_changed = false;
    (void)step(pl);
    CHECK(step(pl | A) == UP && step(pl | A | STAR) == UP && e.turbo == 0 && step(0) == 0); /* no turbo for the D-pad */
    CHECK(!e.map_changed && p.map[PAD_PL] == 0);
    p.shift_map[PAD_A] = B;
    (void)step(pl);
    set_up(pl | A, 1); /* turbo on what the shift layer sends */
    CHECK(e.turbo == B && !e.map_changed);
}

static void test_star_first(void) {
    CHECK(step(STAR) == 0 && step(STAR | L4 | B) == (L4 | B) && step(0) == 0 && step(L4) == L4 && step(0) == 0);
}

int main(void) {
    test_plain();
    test_map();
    test_turbo();
    test_turbo_on_mapped();
    test_star_first();
    test_profile();
    test_shift();
    return check_result();
}
