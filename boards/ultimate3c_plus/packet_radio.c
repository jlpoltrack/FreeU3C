/* WCH's library as a packet radio ("basic mode"). Order and values as in its examples. */
#include "packet_radio.h"

#include <stddef.h>

#include <wchrf.h>

#include "bytes.h"
#include "ch585.h"
#include "p10.h"
#include "soc.h"

#define RECEIVE_SIZE 264U /* the least the library allows */
#define HEADER 2U         /* type and length, before our bytes */
#define TYPE 0x55U
#define HALF_US(us) ((us) * 2U)
#define SEND_AFTER HALF_US(100U - 24U) /* 100 us: a new channel needs 80, and the other end has to start listening */
#define CRC_START 0x555555U
#define EVENTS (RF_STATE_RX | RF_STATE_RX_CRCERR | RF_STATE_TX_FINISH | RF_STATE_TIMEOUT)

static packet_handler_t on_done;
static rfipTx_t send_order;
static rfipRx_t listen_order;
static uint8_t send_buffer[HEADER + PACKET_MAX] __attribute__((aligned(4)));
static uint8_t receive_buffer[RECEIVE_SIZE] __attribute__((aligned(4)));
static bool sending;

static void on_radio(rfRole_States_t state, uint8_t id) {
    (void)id;
    const uint32_t len = receive_buffer[1];
    if ((state & RF_STATE_RX) != 0U && len <= PACKET_MAX) on_done(PACKET_RECEIVED, &receive_buffer[HEADER], len);
    else if ((state & RF_STATE_TX_FINISH) != 0U || sending) on_done(PACKET_SENT, NULL, 0);
    else on_done(PACKET_NOTHING, NULL, 0);
}

bool packet_start(packet_handler_t handler) {
    if (!P10_ASSERT(handler != NULL)) return false;
    on_done = handler;
    rfRoleConfig_t config = {.TxPower = LL_TX_PWR_4_DBM, .rfProcessCB = on_radio, .processMask = EVENTS};
    rfRoleParam_t common = {.accessAddress = 0x71764129U, .crcInit = CRC_START, .properties = LLE_MODE_PHY_2M,
                            .rxMaxLen = PACKET_MAX, .sendInterval = HALF_US(1999U), .sendTime = SEND_AFTER};
    if (RFRole_BasicInit(&config) != SUCCESS || RFRole_SetParam(&common) != SUCCESS) return false;
    send_order = (rfipTx_t){.crcInit = CRC_START, .properties = LLE_MODE_PHY_2M, .txDMA = (uint32_t)send_buffer,
                            .sendTime = SEND_AFTER, .sendCount = 1};
    listen_order = (rfipRx_t){.crcInit = CRC_START, .properties = LLE_MODE_PHY_2M, .rxDMA = (uint32_t)receive_buffer,
                              .rxMaxLen = PACKET_MAX};
    PFIC_ENABLE(0) = 1UL << IRQ_BLE | 1UL << IRQ_BLE_LINK;
    return true;
}

void packet_send(uint32_t id, uint32_t channel, const uint8_t *data, uint32_t len) {
    if (len > PACKET_MAX) return;
    send_buffer[0] = TYPE;
    send_buffer[1] = (uint8_t)len;
    copy_bytes(&send_buffer[HEADER], data, len);
    sending = true;
    const bStatus_t ready = RFIP_SetTxStart();
    send_order.accessAddress = id;
    send_order.frequency = channel;
    const bStatus_t started = RFIP_SetTxParm(&send_order);
    (void)ready; /* if it did not start, no event comes, and air_*.c notice that */
    (void)started;
}

void packet_listen(uint32_t id, uint32_t channel, uint32_t timeout_us) {
    sending = false;
    listen_order.accessAddress = id;
    listen_order.frequency = channel;
    listen_order.timeOut = (uint16_t)HALF_US(timeout_us);
    const bStatus_t started = RFIP_SetRx(&listen_order);
    (void)started; /* as above */
}

void packet_stop(void) {
    if (on_done == NULL) return; /* never started */
    const bStatus_t stopped = RFRole_Stop();
    (void)stopped; /* it may have been idle */
}

void packet_calibrate(void) {
    BLE_RegInit();
}
