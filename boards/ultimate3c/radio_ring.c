#include "radio_ring.h"

#include <stddef.h>

#include "p10.h"

/* Offsets in a pointer block; each is a little-endian u16. The byte at "end" is part of the ring. */
#define PTR_START 0U
#define PTR_END 2U
#define PTR_READ 4U
#define PTR_WRITE 6U

#define PTR_TRIES 4U

#define RINGS_END 0x4FF0U /* both rings lie below their pointer blocks; far above are the core's registers */

typedef struct {
    uint32_t start, end, read, write;
} pointers_t;

static uint32_t read_ptr(const radio_ring_t *ring, uint32_t which) {
    const uint32_t at = (uint32_t)ring->block + which;
    const uint32_t low = ring->window[at];
    const uint32_t high = ring->window[at + 1U];
    return low | (high << 8);
}

/* The core may change a pointer between our reads of its two bytes: so until two in a row agree. */
static uint32_t get_ptr(const radio_ring_t *ring, uint32_t which) {
    uint32_t value = read_ptr(ring, which);
    for (uint32_t i = 0; i < PTR_TRIES; i++) {
        const uint32_t again = read_ptr(ring, which);
        if (again == value) break;
        value = again;
    }
    return value;
}

static void put_ptr(const radio_ring_t *ring, uint32_t which, uint32_t value) {
    const uint32_t at = (uint32_t)ring->block + which;
    ring->window[at] = (uint8_t)(value & 0xFFU);
    ring->window[at + 1U] = (uint8_t)(value >> 8);
}

/* The radio core shares this memory, so its pointers are checked before every use. */
static bool load(const radio_ring_t *ring, pointers_t *p) {
    p->start = get_ptr(ring, PTR_START);
    p->end = get_ptr(ring, PTR_END);
    p->read = get_ptr(ring, PTR_READ);
    p->write = get_ptr(ring, PTR_WRITE);
    return p->start < p->end && p->end < RINGS_END && p->read >= p->start && p->read <= p->end &&
           p->write >= p->start && p->write <= p->end;
}

static uint32_t used(const pointers_t *p) {
    return p->write >= p->read ? p->write - p->read : p->end - p->start + 1U - (p->read - p->write);
}

static uint32_t next(const pointers_t *p, uint32_t at) {
    return at == p->end ? p->start : at + 1U;
}

bool radio_ring_send(const radio_ring_t *ring, uint8_t code, const uint8_t *data, uint16_t len) {
    if (!P10_ASSERT(ring != NULL && ring->window != NULL && (data != NULL || len == 0U))) return false;
    pointers_t p;
    if (!load(ring, &p)) return false;
    /* Strictly less than the free space: a completely full ring would look empty. */
    const uint32_t free_bytes = p.end - p.start + 1U - used(&p);
    if (RADIO_HEADER_SIZE + (uint32_t)len >= free_bytes) return false;
    const uint8_t header[RADIO_HEADER_SIZE] = {RADIO_PACKET_CMD, code, (uint8_t)(len & 0xFFU), (uint8_t)(len >> 8)};
    uint32_t at = p.write;
    for (uint32_t i = 0; i < RADIO_HEADER_SIZE; i++) {
        ring->window[at] = header[i];
        at = next(&p, at);
    }
    for (uint32_t i = 0; i < len; i++) {
        ring->window[at] = data[i];
        at = next(&p, at);
    }
    put_ptr(ring, PTR_WRITE, at);
    return true;
}

bool radio_ring_drained(const radio_ring_t *ring) {
    if (!P10_ASSERT(ring != NULL && ring->window != NULL)) return false;
    pointers_t p;
    return load(ring, &p) && used(&p) == 0U;
}

radio_rx_result_t radio_ring_receive(const radio_ring_t *ring, radio_packet_t *packet) {
    if (!P10_ASSERT(ring != NULL && ring->window != NULL && packet != NULL)) return RADIO_RX_BAD;
    pointers_t p;
    if (!load(ring, &p)) return RADIO_RX_BAD;
    const uint32_t waiting = used(&p);
    if (waiting == 0U) return RADIO_RX_EMPTY;
    if (waiting < RADIO_HEADER_SIZE) return RADIO_RX_BAD;
    uint8_t header[RADIO_HEADER_SIZE];
    uint32_t at = p.read;
    for (uint32_t i = 0; i < RADIO_HEADER_SIZE; i++) {
        header[i] = ring->window[at];
        at = next(&p, at);
    }
    packet->type = header[0];
    packet->code = header[1];
    packet->len = (uint16_t)(header[2] | ((uint32_t)header[3] << 8));
    if (waiting < RADIO_HEADER_SIZE + (uint32_t)packet->len) return RADIO_RX_BAD;
    const bool fits = packet->len <= RADIO_DATA_MAX;
    for (uint32_t i = 0; i < packet->len; i++) { /* bounded by waiting, so by the ring size */
        if (fits) packet->data[i] = ring->window[at];
        at = next(&p, at);
    }
    put_ptr(ring, PTR_READ, at);
    return fits ? RADIO_RX_PACKET : RADIO_RX_TOO_LONG;
}
