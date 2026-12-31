#include "report_pacer.h"

#include <stddef.h>

#include "p10.h"

bool report_pacer_due(report_pacer_t *p, const pad_input_t *in, uint32_t now_ms, uint32_t interval_ms) {
    if (!P10_ASSERT(p != NULL && in != NULL)) return false;
    const bool buttons = in->buttons != p->sent.buttons;
    const bool analog =
        in->lt != p->sent.lt || in->rt != p->sent.rt ||
        in->lx != p->sent.lx || in->ly != p->sent.ly || in->rx != p->sent.rx || in->ry != p->sent.ry;
    const bool waited = now_ms - p->sent_ms >= interval_ms; /* unsigned, so the clock may wrap */
    if (p->started && !buttons && !(analog && waited)) return false;
    *p = (report_pacer_t){.sent = *in, .sent_ms = now_ms, .started = true};
    return true;
}
