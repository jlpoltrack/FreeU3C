/* The radio as a plain packet radio at 2.4 GHz, for the link between the pad and its adapter. One thing at a time. */
#ifndef PACKET_RADIO_H
#define PACKET_RADIO_H

#include <stdbool.h>
#include <stdint.h>

#define PACKET_MAX 32U

typedef enum {
    PACKET_SENT,
    PACKET_RECEIVED,
    PACKET_NOTHING /* nothing came in time, or it was damaged */
} packet_event_t;

/* Called from the radio's interrupt when packet_send or packet_listen is done; may start the next. data: only for PACKET_RECEIVED. */
typedef void (*packet_handler_t)(packet_event_t event, const uint8_t *data, uint32_t len);

/* Once, after ble_radio_start. */
bool packet_start(packet_handler_t handler) __attribute__((warn_unused_result));

/* id: only a radio that listens for the same one gets the packet. channel: 0 to 39, 2 MHz apart. */
void packet_send(uint32_t id, uint32_t channel, const uint8_t *data, uint32_t len);
void packet_listen(uint32_t id, uint32_t channel, uint32_t timeout_us); /* at most 32000 */

/* Ends either without a call to the handler. Not from the handler. */
void packet_stop(void);

/* The radio drifts with temperature: every few minutes, while stopped. */
void packet_calibrate(void);

#endif
