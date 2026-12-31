/* Power of Ten helpers (Holzmann, JPL): bounded waits (rule 2) and recoverable assertions (rule 5). */
#ifndef P10_H
#define P10_H

#include <stdbool.h>
#include <stdint.h>

/* Called when P10_ASSERT fails: log, count or reset as the project decides. Define it once. */
void p10_assert_failed(const char *file, int line);

/* Side-effect-free check that yields its result, so the caller recovers:
 *   if (!P10_ASSERT(len <= sizeof(buf))) return ERR_ARG; */
#define P10_ASSERT(e) ((e) ? true : (p10_assert_failed(__FILE_NAME__, __LINE__), false))

/* Poll cond at most max_polls times; ok is false if it never held. A safety bound, not a delay:
 *   bool ready; P10_WAIT_UNTIL(RCC->CR & RCC_CR_HSIRDY, 100000U, ready); if (!ready) fault(); */
#define P10_WAIT_UNTIL(cond, max_polls, ok)                       \
    do {                                                          \
        uint32_t p10_left_ = (max_polls);                         \
        while (p10_left_ != 0U && !(cond)) p10_left_--;           \
        (ok) = (p10_left_ != 0U);                                 \
    } while (0)

#endif
