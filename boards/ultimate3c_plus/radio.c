/* The library only starts with the first wireless link (le_link.c or dongle_link.c), so a fault in it leaves USB and the bootloader keys. */
#include "radio.h"

#include <stddef.h>

#include <CH58xBLE_LIB.h>

#include "adc.h"
#include "ble_radio.h"
#include "ch585.h"
#include "chacha.h"
#include "crc32.h"
#include "p10.h"
#include "soc_ch585.h"

#define MEMORY_SIZE (12U * 1024U) /* WCH's default is 6 KB for short packets */
#define PACKETS 5U
#define PACKET_SIZE 251U /* the longest. Pairing with today's hosts needs more than 69 */
#define PACKETS_PER_EVENT 2U
#define KEY_WORDS 8U
#define NOT_USED 1U /* any address but 0: tells the library to keep pairings, which ble_pairing.c does */
#define EVENTS_PER_TICK 8U
#define CALIBRATE_MS 120000U /* as in WCH's examples: the radio drifts with temperature */
#define LIBRARY_VERSION "CH585_BLE_LIB_V1.5"

/* The library jumps through this into the part of its interrupt that may be interrupted. */
extern uint32_t g_LLE_IRQLibHandlerLocation;
uint32_t g_LLE_IRQLibHandlerLocation;
/* The library only calls this for a kind of channel that we never open. */
void L2CAP_FlowCtrlCredit(void);

static uint32_t memory[MEMORY_SIZE / 4U];
static uint32_t calibrated_ms;
static bool failed;
static struct {
    uint32_t key[KEY_WORDS], block[16], left; /* unused words at the end of the block */
    bool seeded;
} rng;

bool radio_start(void) {
    return !failed;
}

bool ble_radio_give_up(void) {
    if (soc_radio_failed_before()) return false;
    soc_note_radio_failure();
    failed = true;
    return true;
}

__attribute__((interrupt)) void ble_irq_handler(void); /* the vector table names it */
__attribute__((interrupt)) void ble_irq_handler(void) {
    BB_IRQLibHandler();
}

void L2CAP_FlowCtrlCredit(void) {
}

/* About 10 ms of noise in the converter's lowest bits: at least one bit from each reading, so 256 or more in all. */
static void seed_random(void) {
    for (uint32_t i = 0; i < KEY_WORDS; i++) {
        uint32_t crc = CRC32_START;
        for (uint32_t k = 0; k < 32U; k++) {
            const uint32_t sample[2] = {SYSTICK_COUNT, adc_read((adc_input_t)(k % 4U))};
            crc = crc32_update(crc, (const uint8_t *)sample, sizeof(sample));
        }
        rng.key[i] = crc;
    }
    rng.seeded = true;
}

/* The library makes its keys from this. Each block also makes the next key, so an old number cannot be found out later. */
uint32_t ble_radio_random(void) {
    if (!rng.seeded) seed_random();
    const uint32_t saved = soc_irq_off();
    if (rng.left == 0U) {
        uint32_t in[16] = {0x61707865U, 0x3320646EU, 0x79622D32U, 0x6B206574U};
        for (uint32_t i = 0; i < KEY_WORDS; i++) in[4U + i] = rng.key[i];
        in[13] = SYSTICK_COUNT;
        in[14] = soc_millis();
        chacha_block(in, rng.block);
        for (uint32_t i = 0; i < KEY_WORDS; i++) rng.key[i] = rng.block[i];
        rng.left = KEY_WORDS;
    }
    const uint32_t number = rng.block[16U - rng.left];
    rng.block[16U - rng.left] = 0;
    rng.left--;
    soc_irq_restore(saved);
    return number;
}

/* Never called, as ble_pairing.c replaces what would, but the library wants them. */
static uint32_t no_flash(uint32_t address, uint32_t words, uint32_t *data) {
    (void)address;
    (void)words;
    (void)data;
    return FAILURE;
}

bool ble_radio_start(const uint8_t address[6]) {
    static const uint8_t version[] = LIBRARY_VERSION;
    if (!P10_ASSERT(address != NULL) || tmos_memcmp(VER_LIB, version, sizeof(version) - 1U) == FALSE) return false;
    if (!rng.seeded) seed_random();
    g_LLE_IRQLibHandlerLocation = (uint32_t)LLE_IRQLibHandler;
    PFIC_PRIORITY(IRQ_BLE_LINK) = PFIC_PRIORITY_LOWEST;
    bleConfig_t c = {
        .MEMAddr = (uint32_t)memory,
        .MEMLen = MEMORY_SIZE,
        .SNVAddr = NOT_USED,
        .SNVNum = 1, /* pairings */
        .BufNumber = PACKETS,
        .BufMaxLen = PACKET_SIZE,
        .TxNumEvent = PACKETS_PER_EVENT,
        .TxPower = LL_TX_PWR_4_DBM,
        .ConnectNumber = 1,
        .srandCB = ble_radio_random,
        .readFlashCB = no_flash,
        .writeFlashCB = no_flash,
    };
    for (uint32_t i = 0; i < 6U; i++) c.MacAddr[i] = address[i];
    /* Without a clock of ours the library times itself by the radio's crystal, which never stops here. */
    if (BLE_LibInit(&c) != SUCCESS || TMOS_TimerInit(NULL) != SUCCESS) return false;
    calibrated_ms = soc_millis(); /* BLE_LibInit did it */
    return true;
}

void ble_radio_task(uint32_t now_ms) {
    if (now_ms - calibrated_ms >= CALIBRATE_MS) {
        calibrated_ms = now_ms;
        BLE_RegInit();
    }
    for (uint32_t i = 0; i < EVENTS_PER_TICK; i++) TMOS_SystemProcess();
}
