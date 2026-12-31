#include "console_ep0.h"

#include <stdbool.h>
#include <stdint.h>

#include "p10.h"
#include "soc.h"
#include "tusb.h"
#include "usb_console.h"
#include "usb_trace.h"
#include "yc3121.h"

#define TRACES 64U
#define KINDS 3U /* reports 1 to 3 */
#define WRONG_KEPT 4U
#define WRONG_BYTES 8U
#define NONE 0xFFU
#define STREAM_ID 4U
#define STREAM_SIZE 20U /* as the gamepad's */
#define GET_ID 2U
#define SYSTICK_COUNT REG32(0xE000E018U)
#define SYSTICK_LOAD REG32(0xE000E014U)

typedef struct {
    uint8_t report, bytes, first[WRONG_BYTES];
} wrong_t;

static const uint8_t size[KINDS] = {7, 55, 63}; /* without the ID: 8 and 56 bytes on the bus, and 64, which the driver refuses */
static trace_t traces[TRACES];
static uint32_t trace_count;
static trace_t now;
static uint32_t late_us;
static uint32_t way;
static uint32_t unknown; /* reads of a report that doesn't exist: refused by the stack */
static bool quiet;     /* no trace */
static bool streaming;
static uint32_t stream_ms;
static uint32_t good[KINDS], bad[KINDS];
static wrong_t wrong[WRONG_KEPT];
static uint32_t wrong_count;

uint32_t refuse_way(void) {
    return way;
}

void trace_begin(void) {
    if (late_us != 0U) soc_delay_us(late_us);
    if (quiet) return;
    now = (trace_t){.ms = soc_millis(), .ticks = (uint16_t)SYSTICK_COUNT, .taken = NONE};
}

void trace_setup(const uint8_t *setup, uint32_t len) {
    if (quiet) return;
    now.length = (uint8_t)len;
    now.setup[0] = setup[0];
    now.setup[1] = setup[1];
    now.setup[2] = setup[6];
    now.setup[3] = setup[7];
}

void trace_registers(uint32_t status, uint32_t empty) {
    if (quiet) return;
    now.status = (uint8_t)status;
    now.empty = (uint8_t)empty;
    now.full = USB_FULL;
    now.length_after = USB_LENGTH(0);
    if ((status & USB_STATUS_SETUP) == 0U) now.length = now.length_after;
}

void trace_taken(uint32_t len) {
    now.taken = (uint8_t)len;
}

void trace_end(void) {
    if (quiet || ((now.status & 0x11U) | (now.empty & 1U)) == 0U) return; /* another endpoint */
    now.length_end = USB_LENGTH(0);
    now.status_end = USB_STATUS;
    traces[trace_count % TRACES] = now;
    trace_count++;
}

void ep0_late(void) {
    static const uint8_t times[] = {0, 40, 60, 100};
    static uint32_t index;
    index = (index + 1U) % sizeof(times);
    late_us = times[index];
    console_text("interrupt late by us: ");
    console_number(late_us);
    console_text("\n");
}

void ep0_refuse(void) {
    way = (way + 1U) % 4U;
    console_text((way & REFUSE_STALL_FIRST) != 0U ? "refuse: stall, empty the FIFO" : "refuse: empty the FIFO, stall");
    console_text((way & REFUSE_NO_TRIGGER) != 0U ? ", no trigger\n" : ", trigger\n");
}

void ep0_trace(void) {
    quiet = !quiet;
    console_text(quiet ? "trace: off\n" : "trace: on\n");
}

void ep0_stream(void) {
    streaming = !streaming;
    console_text(streaming ? "input reports: on\n" : "input reports: off\n");
}

void ep0_poll(void) {
    static uint8_t report[STREAM_SIZE];
    const uint32_t ms = soc_millis();
    if (!streaming || ms == stream_ms || !tud_hid_ready()) return;
    stream_ms = ms;
    report[0]++;
    (void)tud_hid_report(STREAM_ID, report, sizeof(report));
}

static void put_hex(const uint8_t *bytes, uint32_t n) {
    if (!P10_ASSERT(bytes != NULL && n <= WRONG_BYTES)) return;
    for (uint32_t i = 0; i < n; i++) console_hex(bytes[i], 2);
    console_text(" ");
}

static void show_trace(const trace_t *t) {
    const uint8_t start[4] = {t->status, t->empty, t->full, t->length};
    const uint8_t end[4] = {t->length_after, t->length_end, t->status_end, t->taken};
    console_text("t ");
    console_number(t->ms * 1000U + (SYSTICK_LOAD - t->ticks) * 1000U / (SYSTICK_LOAD + 1U));
    console_text(" ");
    put_hex(start, sizeof(start));
    put_hex(end, sizeof(end));
    put_hex(t->setup, sizeof(t->setup));
    console_text("\n");
}

static void show_counts(void) {
    console_text("unknown reports asked for: ");
    console_number(unknown);
    console_text("\n");
    unknown = 0;
    for (uint32_t i = 0; i < KINDS; i++) {
        console_text("report ");
        console_number(i + 1U);
        console_text(" right ");
        console_number(good[i]);
        console_text(" wrong ");
        console_number(bad[i]);
        console_text("\n");
        good[i] = bad[i] = 0;
    }
    for (uint32_t i = 0; i < wrong_count && i < WRONG_KEPT; i++) {
        console_text("wrong: report ");
        console_number(wrong[i].report);
        console_text(", bytes ");
        console_number(wrong[i].bytes);
        console_text(", starts ");
        put_hex(wrong[i].first, WRONG_BYTES);
        console_text("\n");
    }
    wrong_count = 0;
}

void ep0_show(void) {
    static trace_t copy[TRACES];
    const uint32_t irq = soc_irq_off();
    const uint32_t count = trace_count;
    for (uint32_t i = 0; i < TRACES; i++) copy[i] = traces[i];
    trace_count = 0;
    soc_irq_restore(irq);
    show_counts();
    console_text("interrupts ");
    console_number(count);
    console_text("\nt us, status empty full length, length after the request and at the end, status at the end, taken, setup 0 1 6 7\n");
    for (uint32_t i = count > TRACES ? count - TRACES : 0U; i < count; i++) show_trace(&copy[i % TRACES]);
}

const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance) {
    (void)instance;
    static const uint8_t descriptor[] = {
        0x06, 0x00, 0xFF, 0x09, 0x01, 0xA1, 0x01,             /* vendor page, one collection */
        0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08,             /* bytes */
        0x85, 0x01, 0x09, 0x01, 0x95, 0x07, 0xB1, 0x02,       /* feature reports 1 to 3 */
        0x85, 0x02, 0x09, 0x02, 0x95, 0x37, 0xB1, 0x02,
        0x85, 0x03, 0x09, 0x03, 0x95, 0x3F, 0xB1, 0x02,
        0x85, 0x04, 0x09, 0x04, 0x95, STREAM_SIZE, 0x81, 0x02, 0xC0}; /* input report 4 */
    _Static_assert(sizeof(descriptor) == CONSOLE_REPORT_SIZE, "usb_console.c announces this size");
    return descriptor;
}

/* Each time the pattern starts one higher, so an old answer shows. */
uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type, uint8_t *buffer, uint16_t reqlen) {
    static uint8_t start;
    (void)instance;
    const uint16_t len = size[GET_ID - 1U];
    if (report_id > KINDS) unknown++;
    if (report_id != GET_ID || type != HID_REPORT_TYPE_FEATURE || reqlen < len) return 0;
    start++;
    for (uint32_t i = 0; i < len; i++) buffer[i] = (uint8_t)(start + i);
    return len;
}

/* Right: the full size, and every byte one more than the one before. */
void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type, const uint8_t *buffer, uint16_t bufsize) {
    (void)instance;
    (void)type;
    const uint32_t kind = report_id >= 1U && report_id <= KINDS ? report_id - 1U : 0U;
    bool right = report_id == kind + 1U && bufsize == size[kind];
    for (uint32_t i = 1; right && i < bufsize; i++) right = buffer[i] == (uint8_t)(buffer[0] + i);
    if (right) {
        good[kind]++;
        return;
    }
    bad[kind]++;
    if (wrong_count < WRONG_KEPT) {
        wrong[wrong_count] = (wrong_t){.report = report_id, .bytes = (uint8_t)bufsize};
        for (uint32_t i = 0; i < WRONG_BYTES && i < bufsize; i++) wrong[wrong_count].first[i] = buffer[i];
    }
    wrong_count++;
}
