/* Switch Pro Controller, over USB and Bluetooth. Protocol: https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering */
#ifndef MODE_SWITCH_H
#define MODE_SWITCH_H

#include "mode.h"
#include "report_pacer.h"

#define SWITCH_USB_REPORT_SIZE 64U
#define SWITCH_BT_REPORT_SIZE 49U
#define SWITCH_REPLY_DATA 35U
#define SWITCH_REPLIES 4U

typedef struct {
    uint8_t id;  /* 0x21: answer to a subcommand; 0x81: answer to a USB command */
    uint8_t ack; /* 0x21 only */
    uint8_t code;
    uint8_t data[SWITCH_REPLY_DATA];
} switch_reply_t;

typedef struct {
    switch_reply_t replies[SWITCH_REPLIES];
    uint8_t reply_count;
    uint8_t report_mode; /* 0x30 full, 0x3F simple; 0 = USB, and the host has not asked for reports yet */
    bool motion_on;
    bool rumble_on;
    uint32_t sent_ms;
    report_pacer_t simple; /* for the simple report */
    motion_t history[3]; /* newest first */
} mode_switch_t;

extern const uint8_t switch_usb_descriptor[];
extern const uint16_t switch_usb_descriptor_len;
extern const uint8_t switch_bt_descriptor[];
extern const uint16_t switch_bt_descriptor_len;

void switch_start(mode_switch_t *w, pad_link_t link);
bool switch_next_report(mode_switch_t *w, const mode_config_t *c, const pad_state_t *s, pad_report_t *out)
    __attribute__((warn_unused_result));
void switch_output(mode_switch_t *w, mode_config_t *c, const uint8_t *data, uint32_t len);

#endif
