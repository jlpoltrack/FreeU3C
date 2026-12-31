/* What TinyUSB's driver for this USB block (dcd_wch_usbfs.c) leaves out: stopping, and waking a host. */
#include "ch585.h"
#include "device/dcd.h"
#include "tusb.h"
#include "soc.h"
#include "usb_link.h"

#define RESUME_MS 8U /* as in WCH's examples; the USB standard wants 1 to 15 */

static volatile bool was_reset;
static bool resuming;
static uint32_t resume_ms;

void usb_irq_handler(void) __attribute__((interrupt));
void usb_irq_handler(void) {
    dcd_int_handler(0);
}

/* TinyUSB calls it for every event. */
void tud_event_hook_cb(uint8_t rhport, uint32_t event, bool in_isr) {
    (void)rhport;
    (void)in_isr;
    if (event == (uint32_t)DCD_EVENT_BUS_RESET) was_reset = true;
}

bool usb_dcd_was_reset(void) {
    return was_reset;
}

bool dcd_deinit(uint8_t rhport) {
    (void)rhport;
    resuming = false;
    USB_CONTROL = 0; /* also the port and the USB block's interrupts */
    PFIC_CLEAR(0) = 1UL << IRQ_USB;
    return true;
}

static void end_resume(void) {
    USB_PORT &= (uint8_t)~USB_PORT_LOW_SPEED;
    resuming = false;
}

/* pad.cmake gives the driver's own, empty function another name. */
void dcd_remote_wakeup(uint8_t rhport) {
    (void)rhport;
    if (resuming) return;
    USB_PORT |= USB_PORT_LOW_SPEED; /* usb_dcd_poll ends it */
    resume_ms = soc_millis();
    resuming = true;
}

void usb_dcd_poll(void) {
    if (resuming && soc_millis() - resume_ms >= RESUME_MS) end_resume();
}
