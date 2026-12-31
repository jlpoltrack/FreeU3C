/* Lamps of the staged test image. What each pattern means: docs/second-session.md, part D. */
#include "stages.h"

#include <stdbool.h>
#include <stddef.h>

#include "p10.h"
#include "pins.h"
#include "radio_core.h"
#include "radio_ring.h"
#include "radio_source.h"
#include "soc.h"

#define STEP_MS 1000U
#define SHOW_MS 4000U
#define PART_MS 100U
#define RING_BYTES 8U

typedef struct {
    uint16_t block, start, end;
    led_t lamp;
} ring_facts_t;

static void wait_ms(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += PART_MS) {
        soc_watchdog_kick();
        soc_delay_ms(PART_MS);
    }
}

static void all_off(void) {
    for (uint32_t i = 0; i < (uint32_t)LED_COUNT; i++) board_led((led_t)i, false);
}

/* Three answers on player lights 1, 2 and 4, for SHOW_MS. */
static void show(bool one, bool two, bool four) {
    board_led(LED_PLAYER1, one);
    board_led(LED_PLAYER2, two);
    board_led(LED_PLAYER4, four);
    wait_ms(SHOW_MS);
    all_off();
    wait_ms(STEP_MS);
}

/* 1: it lies where it should. 2: its pointers are inside. 4: it is empty. */
static void show_ring(const ring_facts_t *r) {
    if (!P10_ASSERT(r != NULL)) return;
    uint32_t at[RING_BYTES / 2U];
    const volatile uint8_t *block = &radio_window()[r->block];
    for (uint32_t i = 0; i < RING_BYTES / 2U; i++) at[i] = block[2U * i] | ((uint32_t)block[2U * i + 1U] << 8);
    board_led(LED_BATTERY, true);
    board_led(r->lamp, true);
    show(at[0] == r->start && at[1] == r->end,
         at[2] >= r->start && at[2] <= r->end && at[3] >= r->start && at[3] <= r->end, at[2] == at[3]);
}

static void show_rings(void) {
    static const ring_facts_t rx = {RADIO_RING_RX, 0x1C00, 0x1FFF, LED_LINK};
    static const ring_facts_t tx = {RADIO_RING_TX, 0x4C80, 0x4FE0, LED_FUNCTION};
    all_off();
    wait_ms(STEP_MS);
    show_ring(&rx);
    show_ring(&tx);
}

void stage_done(stage_t stage) {
    static const led_t lamp[STAGE_COUNT] = {LED_BATTERY, LED_PLAYER1, LED_PLAYER2, LED_PLAYER4, LED_LINK, LED_FUNCTION};
    if (!P10_ASSERT(stage < STAGE_COUNT)) return;
    if (stage == STAGE_RADIO) show_rings();
    for (uint32_t i = 0; i <= (uint32_t)stage; i++) board_led(lamp[i], true);
    if (stage != STAGE_USB) wait_ms(STEP_MS); /* a host wouldn't wait */
}

/* Status and Mapping without the battery light. For the radio: 1 = microcode found, 2 = core ready, so what is left is the copy. */
void stage_stop(stop_t why) {
    all_off();
    board_led(LED_LINK, true);
    board_led(LED_FUNCTION, true);
    if (why == STOP_RADIO) {
        board_led(LED_BATTERY, true);
        show(radio_source() != NULL, radio_was_ready(), false);
    } else show(why == STOP_BATTERY, why == STOP_HOME, why == STOP_IDLE);
}
