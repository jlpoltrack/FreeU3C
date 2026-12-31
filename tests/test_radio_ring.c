/* Radio ring on a fake 64 KB window: one side sends, the other receives through the same pointers. */
#include <stddef.h>

#include "check.h"
#include "radio_ring.h"

static uint8_t mem[0x10000];
static const radio_ring_t RING = {mem, RADIO_RING_TX};

static void set(uint32_t which, uint32_t v) {
    mem[RADIO_RING_TX + which] = (uint8_t)(v & 0xFFU);
    mem[RADIO_RING_TX + which + 1U] = (uint8_t)(v >> 8);
}

static uint32_t get(uint32_t which) {
    return mem[RADIO_RING_TX + which] | ((uint32_t)mem[RADIO_RING_TX + which + 1U] << 8);
}

static void reset(uint32_t start, uint32_t end, uint32_t at) {
    set(0, start);
    set(2, end);
    set(4, at);
    set(6, at);
}

static void test_layout(void) {
    const uint8_t d[] = {7, 8};
    reset(0x100, 0x1FF, 0x1FE); /* wraps after the byte at "end" */
    CHECK(radio_ring_send(&RING, 0x15, d, 2));
    CHECK(mem[0x1FE] == 1 && mem[0x1FF] == 0x15 && mem[0x100] == 2 && mem[0x101] == 0 && mem[0x102] == 7);
    CHECK(mem[0x103] == 8 && get(6) == 0x104U && get(4) == 0x1FEU);
}

static void test_round_trips(void) {
    static radio_packet_t p;
    uint8_t d[RADIO_DATA_MAX];
    for (uint32_t i = 0; i < RADIO_DATA_MAX; i++) d[i] = (uint8_t)(i * 7U);
    reset(0x200, 0x345, 0x200);
    for (uint32_t n = 0; n <= RADIO_DATA_MAX; n++) {
        CHECK(radio_ring_send(&RING, (uint8_t)(n & 0xFFU), d, (uint16_t)n));
        CHECK(radio_ring_receive(&RING, &p) == RADIO_RX_PACKET);
        CHECK(p.type == RADIO_PACKET_CMD && p.code == (n & 0xFFU) && p.len == n);
        for (uint32_t i = 0; i < n; i++) CHECK(p.data[i] == d[i]);
        CHECK(radio_ring_receive(&RING, &p) == RADIO_RX_EMPTY);
    }
}

static void test_full(void) {
    static radio_packet_t p;
    const uint8_t d[8] = {0};
    reset(0x100, 0x10A, 0x105); /* 11 bytes, so 10 usable */
    CHECK(!radio_ring_send(&RING, 1, d, 7) && get(6) == 0x105U);
    CHECK(radio_ring_send(&RING, 1, d, 6));
    CHECK(!radio_ring_send(&RING, 1, NULL, 0));
    CHECK(radio_ring_receive(&RING, &p) == RADIO_RX_PACKET && p.len == 6);
}

/* The size of the stock SDP record: long to send, and too long for our receive buffer. */
static void test_long(void) {
    static radio_packet_t p;
    static const uint8_t d[553] = {0xAA};
    reset(0x100, 0x460, 0x400);
    CHECK(radio_ring_send(&RING, 0xA0, d, sizeof(d)));
    CHECK(mem[0x402] == 0x29 && mem[0x403] == 0x02 && mem[0x404] == 0xAA);
    CHECK(radio_ring_send(&RING, 0x11, NULL, 0));
    CHECK(radio_ring_receive(&RING, &p) == RADIO_RX_TOO_LONG && p.code == 0xA0 && p.len == 553U);
    CHECK(radio_ring_receive(&RING, &p) == RADIO_RX_PACKET && p.code == 0x11 && p.len == 0U);
}

static void test_corrupt(void) {
    static radio_packet_t p;
    reset(0x100, 0x1FF, 0x250); /* outside */
    CHECK(!radio_ring_send(&RING, 1, NULL, 0) && radio_ring_receive(&RING, &p) == RADIO_RX_BAD);
    reset(0x4C80, 0x8FFF, 0x7FF0); /* reaches the registers */
    CHECK(!radio_ring_send(&RING, 1, NULL, 0) && mem[0x7FF0] == 0);
    reset(0x100, 0x100, 0x100); /* no size */
    CHECK(!radio_ring_send(&RING, 1, NULL, 0));
    reset(0x100, 0x1FF, 0x110);
    set(6, 0x112); /* part of a header */
    CHECK(radio_ring_receive(&RING, &p) == RADIO_RX_BAD);
    mem[0x112] = 50;
    mem[0x113] = 0;
    set(6, 0x115); /* header claims more than is there */
    CHECK(radio_ring_receive(&RING, &p) == RADIO_RX_BAD && get(4) == 0x110U);
}

int main(void) {
    test_layout();
    test_round_trips();
    test_full();
    test_long();
    test_corrupt();
    CHECK(asserts_hit == 0);
    return check_result();
}
