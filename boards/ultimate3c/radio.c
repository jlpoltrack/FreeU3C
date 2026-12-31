#include "radio_core.h"

#include <stddef.h>

#include "p10.h"
#include "radio_blob.h"
#include "radio_source.h"
#include "rom.h"
#include "soc.h"
#include "yc3121.h"

#define WAKEUP_START 0x94U
#define WAKEUP_RUN 0x9CU
#define WAKEUP_HOLD 0x04U
#define READY_POLLS 1000U /* 1 ms each; the stock app waits for ever */
#define COPY_POLLS 100000U
#define DMA_RADIO 6
#define RAM_PART 0x1000U
#define CORE_RAM 0x8000U /* the core's registers come after it */
/* Power-domain registers. Only 0 and 1 may ever be written: 5 and 6 control the battery charger on a
 * related chip. Values from the stock app; its first start step after reset. */
#define POWER_0_VALUE 0x3084CF0FU
#define POWER_1_SET 0x00D00000U
#define POWER_1_CLEAR 0x00020000U

static uint32_t ready_ms;
static bool was_ready;

volatile uint8_t *radio_window(void) {
    return (volatile uint8_t *)RADIO_WINDOW;
}

static void power_write(uint32_t index, uint32_t value) {
    if (!P10_ASSERT(index <= 1U)) return;
    for (uint32_t i = 0; i < 4U; i++) {
        BT_POWER_DATA(i) = (uint8_t)((value >> (8U * i)) & 0xFFU);
        soc_delay_us(1);
    }
    BT_POWER_WRITE = (uint8_t)(1U << index);
    soc_delay_ms(1);
}

uint32_t radio_ready_ms(void) {
    return ready_ms;
}

bool radio_was_ready(void) {
    return was_ready;
}

/* The stock app also waits after every byte; why is unknown. */
static void clear_ram(uint32_t offset) {
    for (uint32_t i = 0; i < RAM_PART; i++) {
        radio_window()[offset + i] = 0;
        soc_delay_us(1);
    }
}

/* By DMA, as in the stock app. */
static bool copy_to_core(uint32_t dest, const radio_part_t *part, uint8_t dma_config) {
    if (part->len == 0U) return true;
    DMA_CONFIG(DMA_RADIO) = dma_config;
    DMA_SRC(DMA_RADIO) = (uint32_t)part->data;
    DMA_DEST(DMA_RADIO) = dest;
    DMA_LEN(DMA_RADIO) = ((uint32_t)part->len << 16) | part->len;
    DMA_START(DMA_RADIO) = DMA_START_GO;
    bool done;
    P10_WAIT_UNTIL((DMA_STATUS(DMA_RADIO) & DMA_STATUS_DONE) != 0U, COPY_POLLS, done);
    DMA_CONFIG(DMA_RADIO) = 0;
    return done;
}

static bool load_microcode(const radio_part_t *ucode) {
    BT_UCODE_LO = 0;
    BT_UCODE_HI = 0;
    BT_UCODE_CTRL = 0x80;
    const bool done = copy_to_core(BT_UCODE_DATA, ucode, DMA_FIXED_DEST);
    BT_UCODE_CTRL = 0;
    return done;
}

static bool load_blob(const uint8_t *data) {
    radio_blob_t blob;
    radio_part_t part;
    if (!radio_blob_open(&blob, data, RADIO_BLOB_SIZE, &part) || !load_microcode(&part)) return false;
    radio_blob_result_t r = radio_blob_next(&blob, &part);
    while (r == RADIO_BLOB_PART) { /* each pass moves on in the blob, which has an end */
        if ((uint32_t)part.addr + part.len > CORE_RAM || !copy_to_core(RADIO_WINDOW + part.addr, &part, 0)) return false;
        r = radio_blob_next(&blob, &part);
    }
    return r == RADIO_BLOB_END;
}

pad_link_t radio_link(void) {
    return LINK_BT;
}

bool radio_start(void) {
    const uint8_t *blob = radio_source();
    if (blob == NULL) return false; /* the core stays as the bootloader left it */
    SYSCTRL_CLK_CLS &= ~SYSCTRL_CLK_CLS_BT;
    WAKEUP_BT = WAKEUP_START;
    soc_delay_ms(10);
    BT_RESET = 1;
    soc_delay_ms(1);
    bool ready = false;
    for (ready_ms = 0; ready_ms < READY_POLLS && !ready; ready_ms++) {
        ready = (BT_CONFIG & BT_CONFIG_EVENT) != 0U;
        soc_delay_ms(1);
    }
    was_ready = ready;
    if (!ready) return false;
    BT_CONFIG &= (uint8_t)~BT_CONFIG_EVENT;
    power_write(1, rom_power_read(1) | POWER_1_SET);
    power_write(0, POWER_0_VALUE);
    clear_ram(0);
    clear_ram(0x4000);
    if (!load_blob(blob)) return false;
    WAKEUP_BT = WAKEUP_RUN;
    soc_delay_ms(100);
    power_write(1, rom_power_read(1) & ~POWER_1_CLEAR);
    return true;
}

void radio_events_taken(void) {
    if ((BT_CONFIG & BT_CONFIG_EVENT) == 0U) return;
    BT_CONFIG &= (uint8_t)~BT_CONFIG_EVENT;
    RADIO_HOLD = 0;
    WAKEUP_BT &= (uint8_t)~WAKEUP_HOLD;
}
