/* Host test for radio_blob, on made-up data: no vendor bytes. */
#include <stddef.h>

#include "check.h"
#include "radio_blob.h"

/* 3 bytes of microcode, records of 2 and 0 bytes, then a trailing zero word */
static const uint8_t BLOB[] = {0x00, 0x02, 0xAA, 0x55, 3,    0,    0x11, 0x22, 0x33, 0xAA, 0x55, 2,   0,
                               0x34, 0x12, 0x77, 0x88, 0xAA, 0x55, 0,    0,    0x00, 0x40, 0,    0};
#define RECORDS_END 23U

static void test_walk(void) {
    radio_blob_t b;
    radio_part_t p = {0};
    CHECK(radio_blob_open(&b, BLOB, sizeof(BLOB), &p));
    CHECK(p.len == 3U && p.data == &BLOB[6]);
    CHECK(radio_blob_next(&b, &p) == RADIO_BLOB_PART);
    CHECK(p.len == 2U && p.addr == 0x1234U && p.data == &BLOB[15]);
    CHECK(radio_blob_next(&b, &p) == RADIO_BLOB_PART);
    CHECK(p.len == 0U && p.addr == 0x4000U);
    CHECK(radio_blob_next(&b, &p) == RADIO_BLOB_END);
    CHECK(b.pos == RECORDS_END);
}

/* Every shorter copy must stop cleanly: never PART past the end. */
static void test_truncated(void) {
    for (uint32_t size = 0; size < RECORDS_END; size++) {
        radio_blob_t b;
        radio_part_t p = {0};
        if (!radio_blob_open(&b, BLOB, size, &p)) {
            CHECK(size < 9U);
            continue;
        }
        radio_blob_result_t r = RADIO_BLOB_PART;
        for (int i = 0; i < 3 && r == RADIO_BLOB_PART; i++) {
            r = radio_blob_next(&b, &p);
            CHECK(b.pos <= size);
        }
        const bool clean = size < 11U || size == 17U || size == 18U;
        CHECK(r == (clean ? RADIO_BLOB_END : RADIO_BLOB_BAD));
    }
}

static void test_rejects(void) {
    const uint8_t wrong[] = {0, 2, 0x55, 0xAA, 1, 0, 9};
    const uint8_t empty[] = {0, 2, 0xAA, 0x55, 0, 0, 9};
    radio_blob_t b;
    radio_part_t p;
    CHECK(!radio_blob_open(&b, wrong, sizeof(wrong), &p));
    CHECK(!radio_blob_open(&b, empty, sizeof(empty), &p));
    CHECK(asserts_hit == 0);
    CHECK(!radio_blob_open(&b, NULL, 0, &p));
    CHECK(asserts_hit == 1);
}

int main(void) {
    test_walk();
    test_truncated();
    test_rejects();
    return check_result();
}
