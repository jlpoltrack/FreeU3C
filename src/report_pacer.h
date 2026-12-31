/* Decides when a Bluetooth report is worth sending. Fewer reports save radio power. */
#ifndef REPORT_PACER_H
#define REPORT_PACER_H

#include <stdbool.h>
#include <stdint.h>

#include "pad_input.h"

typedef struct {
    pad_input_t sent;
    uint32_t sent_ms;
    bool started; /* zero the struct on every new connection: the first report then goes out at once */
} report_pacer_t;

/* True if *in should be sent now, and records it as sent. A button change is sent at once, a stick
 * change once interval_ms has passed since the last report, and no change is never sent. */
bool report_pacer_due(report_pacer_t *p, const pad_input_t *in, uint32_t now_ms, uint32_t interval_ms)
    __attribute__((warn_unused_result));

#endif
