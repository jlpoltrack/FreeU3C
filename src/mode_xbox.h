/* Xbox-style: the Xbox 360 packet over USB (what XInput uses), the Xbox One S HID report over Bluetooth Classic and
 * the Xbox Series one over Bluetooth LE. Elite mode differs over Bluetooth only: the reports of an Elite Series 2, with
 * the back buttons as paddles.
 * Buttons go by position: the pad's B is at the bottom, so it is Xbox A. */
#ifndef MODE_XBOX_H
#define MODE_XBOX_H

#include "mode.h"
#include "report_pacer.h"

#define XBOX_USB_REPORT_SIZE 20U
#define XBOX_BT_REPORT_SIZE 16U
#define ELITE_BT_REPORT_SIZE 39U
#define XBOX_LE_REPORT_SIZE 17U
#define ELITE_LE_REPORT_SIZE 20U

typedef struct {
    report_pacer_t pacer;
    bool guide_sent; /* Home as last reported: over Bluetooth it has its own report */
    uint8_t battery_sent; /* 0 = not yet */
    uint32_t battery_ms;
} mode_xbox_t;

extern const uint8_t xbox_bt_descriptor[];
extern const uint16_t xbox_bt_descriptor_len;
extern const uint8_t elite_bt_descriptor[];
extern const uint16_t elite_bt_descriptor_len;
extern const uint8_t xbox_le_descriptor[];
extern const uint16_t xbox_le_descriptor_len;
extern const uint8_t elite_le_descriptor[];
extern const uint16_t elite_le_descriptor_len;

bool xbox_next_report(mode_xbox_t *x, const mode_config_t *c, const pad_state_t *s, pad_report_t *out)
    __attribute__((warn_unused_result));
void xbox_output(mode_config_t *c, const uint8_t *data, uint32_t len);

#endif
