/* Radio core rings: packets of type, code, 16-bit length, data (docs/analysis/radio.md, docs/radio.md).
 * Waking and holding the radio, and any memory barrier it needs, are the caller's job. */
#ifndef RADIO_RING_H
#define RADIO_RING_H

#include <stdbool.h>
#include <stdint.h>

#define RADIO_RING_RX 0x4FF0U /* offsets of the pointer blocks from 0xC0000 */
#define RADIO_RING_TX 0x4FF8U
#define RADIO_PACKET_CMD 1U
#define RADIO_HEADER_SIZE 4U
#define RADIO_DATA_MAX 256U /* received; the longest event known is 170 bytes */

typedef struct {
    volatile uint8_t *window; /* 64 KB: every 16-bit offset is inside it */
    uint16_t block;           /* RADIO_RING_RX or RADIO_RING_TX */
} radio_ring_t;

typedef struct {
    uint8_t type;
    uint8_t code; /* command or event number */
    uint16_t len;
    uint8_t data[RADIO_DATA_MAX];
} radio_packet_t;

typedef enum { RADIO_RX_PACKET, RADIO_RX_EMPTY, RADIO_RX_TOO_LONG, RADIO_RX_BAD } radio_rx_result_t;

/* Queues a command. False if there is no room yet or the ring pointers are not sane. */
bool radio_ring_send(const radio_ring_t *ring, uint8_t code, const uint8_t *data, uint16_t len)
    __attribute__((warn_unused_result));

/* True if the other side has taken everything sent. False if the ring pointers are not sane. */
bool radio_ring_drained(const radio_ring_t *ring) __attribute__((warn_unused_result));

/* Takes one packet. TOO_LONG skips one that does not fit in data, and sets only its header fields. BAD means the ring is corrupt or holds part of a packet; nothing is consumed. */
radio_rx_result_t radio_ring_receive(const radio_ring_t *ring, radio_packet_t *packet)
    __attribute__((warn_unused_result));

#endif
