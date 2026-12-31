/* Start-up and main loop of the firmware, for every pad. */
#include "app.h"
#include "p10.h"
#include "recovery.h"
#include "soc.h"

volatile uint32_t assert_count; /* for a debugger */
volatile int assert_line;

void p10_assert_failed(const char *file, int line) {
    (void)file;
    assert_count++;
    assert_line = line;
}

int main(void) {
    const uint32_t buttons = recovery_start(false);
    app_init(buttons);
    uint32_t last = soc_millis();
    for (;;) {
        const uint32_t now = soc_millis();
        if (now != last) {
            last = now;
            soc_watchdog_kick();
            app_tick(now);
        }
        soc_sleep(last);
    }
}
