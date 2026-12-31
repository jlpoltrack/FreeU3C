/* DualShock 4. Works with computers and phones; a PlayStation also checks a Sony signature, which this
 * pad cannot give. Over Bluetooth it sends short reports until the host asks for the full ones. */
#ifndef MODE_DS4_H
#define MODE_DS4_H

#include "mode.h"
#include "report_pacer.h"

#define DS4_USB_REPORT_SIZE 64U
#define DS4_BT_SHORT_SIZE 10U
#define DS4_BT_FULL_SIZE 78U

typedef struct {
    report_pacer_t pacer;
    uint32_t sent_ms;
    uint8_t counter;
    bool started;
    bool full; /* Bluetooth: the host wants the 78-byte report */
} mode_ds4_t;

extern const uint8_t ds4_usb_descriptor[];
extern const uint16_t ds4_usb_descriptor_len;
extern const uint8_t ds4_bt_descriptor[];
extern const uint16_t ds4_bt_descriptor_len;

bool ds4_next_report(mode_ds4_t *d, const mode_config_t *c, const pad_state_t *s, pad_report_t *out)
    __attribute__((warn_unused_result));
void ds4_output(mode_ds4_t *d, mode_config_t *c, const uint8_t *data, uint32_t len);
uint32_t ds4_get_feature(mode_ds4_t *d, const mode_config_t *c, uint8_t id, uint8_t *out, uint32_t size)
    __attribute__((warn_unused_result));

#endif
