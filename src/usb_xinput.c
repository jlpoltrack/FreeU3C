#include "usb_xinput.h"

#include <stddef.h>

#include "bytes.h"
#include "device/usbd_pvt.h"
#include "p10.h"
#include "tusb.h"

#define PACKET 32U
#define CLASS_DESCRIPTOR 0x21U

static mode_config_t *config;
static uint8_t ep_in, ep_out;
static uint8_t in_buffer[PACKET] __attribute__((aligned(4)));
static uint8_t out_buffer[PACKET] __attribute__((aligned(4)));

void xinput_start(mode_config_t *c) {
    config = c;
}

static void xinput_init(void) {
    ep_in = 0;
    ep_out = 0;
}

static bool xinput_deinit(void) {
    xinput_init();
    return true;
}

static void xinput_reset(uint8_t rhport) {
    (void)rhport;
    xinput_init();
}

static bool listen(uint8_t rhport) {
    return usbd_edpt_xfer(rhport, ep_out, out_buffer, PACKET, false);
}

static uint16_t xinput_open(uint8_t rhport, const tusb_desc_interface_t *itf, uint16_t max_len) {
    if (itf->bInterfaceClass != TUSB_CLASS_VENDOR_SPECIFIC || itf->bInterfaceSubClass != 0x5DU || itf->bNumEndpoints != 2U) return 0;
    const uint8_t *d = tu_desc_next(itf);
    uint16_t used = itf->bLength;
    if (tu_desc_type(d) == CLASS_DESCRIPTOR) {
        used = (uint16_t)(used + tu_desc_len(d));
        d = tu_desc_next(d);
    }
    const uint16_t total = (uint16_t)(used + 2U * sizeof(tusb_desc_endpoint_t));
    if (total > max_len || !usbd_open_edpt_pair(rhport, d, (const uint8_t *)itf + max_len, 2, TUSB_XFER_INTERRUPT, &ep_out, &ep_in)) return 0;
    return listen(rhport) ? total : 0U;
}

static bool xinput_control(uint8_t rhport, uint8_t stage, const tusb_control_request_t *request) {
    (void)rhport;
    (void)stage;
    (void)request;
    return false; /* nothing needed: hosts work without the optional requests */
}

static bool xinput_done(uint8_t rhport, uint8_t ep_addr, xfer_result_t result, uint32_t len) {
    if (ep_addr != ep_out) return true;
    if (result == XFER_RESULT_SUCCESS && config != NULL) mode_output(config, out_buffer, len);
    return listen(rhport);
}

const usbd_class_driver_t *usbd_app_driver_get_cb(uint8_t *driver_count) {
    static const usbd_class_driver_t driver = {
        .name = "XINPUT",
        .init = xinput_init,
        .deinit = xinput_deinit,
        .reset = xinput_reset,
        .open = xinput_open,
        .control_xfer_cb = xinput_control,
        .xfer_cb = xinput_done,
        .xfer_isr = NULL,
        .sof = NULL,
    };
    *driver_count = 1;
    return &driver;
}

bool xinput_ready(void) {
    return tud_ready() && ep_in != 0U && !usbd_edpt_busy(0, ep_in);
}

bool xinput_send(const uint8_t *data, uint32_t len) {
    if (!P10_ASSERT(data != NULL && len <= PACKET) || !xinput_ready()) return false;
    if (!usbd_edpt_claim(0, ep_in)) return false;
    copy_bytes(in_buffer, data, len);
    return usbd_edpt_xfer(0, ep_in, in_buffer, (uint16_t)len, false);
}
