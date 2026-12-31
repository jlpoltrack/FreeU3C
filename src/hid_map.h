/* Lists the reports that a HID report descriptor declares. Bluetooth LE has one characteristic for each. */
#ifndef HID_MAP_H
#define HID_MAP_H

#include <stdint.h>

/* The numbers are those of the Report Reference descriptor. */
typedef enum { HID_INPUT = 1, HID_OUTPUT = 2, HID_FEATURE = 3 } hid_kind_t;

typedef struct {
    uint8_t id, kind; /* hid_kind_t */
    uint16_t bytes;   /* without the ID */
} hid_report_t;

/* Returns how many there are, in the order of the descriptor. 0 if it is damaged, uses push, pop or long items, has
 * reports without an ID or of part of a byte, or more than max of them. */
uint32_t hid_map_reports(const uint8_t *d, uint32_t len, hid_report_t *out, uint32_t max) __attribute__((warn_unused_result));

#endif
