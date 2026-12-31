/* Live values for the settings page, as one HID feature report. web/live.js holds the same layout: change
 * both. Reading them also asks for new ones: they are measured for 1 to 2 s after the last read. */
#ifndef LIVE_H
#define LIVE_H

#include <stdint.h>

#define LIVE_REPORT_ID 5U
#define LIVE_VERSION 1U
#define LIVE_SIZE 60U
#define LIVE_REPORT_SIZE (1U + LIVE_SIZE)
#define LIVE_MS 2000U
#define LIVE_KEEP_MS 1000U /* the start of the 2 s moves this often, and longest_ms begins again */

#define LIVE_USB_POWER 1U /* flags */
#define LIVE_CHARGED 2U
#define LIVE_USB_HOST 4U
#define LIVE_PLAYING 8U /* turbo, a macro or a mapped back button */
#define LIVE_SAVE_FAILED 16U /* the last try */
#define LIVE_RADIO_BUILT_IN 32U /* the radio runs what is in our image; else, on the 3C, the copy that the stock app left in flash */

typedef struct {
    uint8_t version;
    uint8_t flags;
    uint8_t sensor;    /* type, from 1 in the order of imu.c; 0 = none found (yet) */
    uint8_t bluetooth; /* bt_state_t + 1; 0 = off */
    uint32_t ms;       /* since the start */
    uint32_t buttons;  /* pressed */
    uint32_t sent;     /* after mapping, turbo and macros */
    uint16_t raw[4];   /* sticks as measured: left X, left Y, right X, right Y */
    int16_t stick[4];  /* and as sent */
    int16_t accel[3], gyro[3]; /* motion_t */
    int16_t gyro_zero[3];      /* already taken off, in the sensor's own axes */
    int16_t sensor_temp;       /* as the motion sensor gives it, or what the search for one saw: imu_temperature */
    uint16_t chip_temp;        /* ADC value: the datasheet has no formula */
    uint16_t battery_mv;
    uint8_t battery_percent;
    uint8_t asserts;           /* failed checks since the start, at most 255 */
    uint8_t longest_ms;        /* between two passes of the main loop, in the last second or so */
    uint8_t profile;
} live_t;

_Static_assert(sizeof(live_t) == LIVE_SIZE, "layout is shared with the web page");

#endif
