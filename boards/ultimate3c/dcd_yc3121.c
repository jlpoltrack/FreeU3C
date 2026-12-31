/* TinyUSB device driver for the YC3121's USB block, from docs/analysis/usb-gamepad.md. The order of register
 * accesses follows the stock app, which is known to work. Endpoints 0 to 3, full speed, no isochronous.
 * Measured on the pad: USB_LENGTH counts unread bytes while they come in; a packet's flag comes when it is complete. Endpoint 0 holds
 * 64 bytes, a request included. So data of up to 56 bytes always fits behind its request, however late we are. More is refused: it
 * would be cut off and sent again, and the pieces can't be told apart. The host's empty packet after a reply raises no flag. */
#include <stddef.h>

#include "device/dcd.h"
#include "p10.h"
#include "soc_yc3121.h"
#include "tusb.h"
#include "usb_link.h"
#include "usb_trace.h"
#include "yc3121.h"

#define ENDPOINTS 4U
#define PACKET 64U
#define NAK_POLLS 1000U
#define SETUP_SIZE 8U
#define REQUEST_MAX (PACKET - SETUP_SIZE) /* bytes of data that a request may bring */
#define FLAG_POLLS 12U    /* some 5 us: from a packet's last byte to its flag */
#define SETUP_POLLS 60U   /* over 15 us; a request takes 10 */
#define FLUSH_POLLS 400U  /* over 200 us: the host's three tries */
#define QUIET_POLLS 12U
#define EP_BITS 0x0EU /* endpoints 1 to 3 */
#define RESEND_MS 20U
#define RESENDS 3U
#define QUIET_MS 10U   /* no frames for this long = suspended or unplugged; the USB limit is 3 */
#define RESUME_MS 10U  /* the USB rule is 1 to 15 */

typedef struct {
    uint8_t *buffer;
    uint16_t total, done;
    bool active;
} transfer_t;

typedef struct {
    transfer_t in[ENDPOINTS], out[ENDPOINTS];
    uint8_t held[ENDPOINTS][PACKET]; /* a packet that arrived before the stack asked for it */
    uint8_t held_len[ENDPOINTS];
    bool holding[ENDPOINTS];
    uint8_t stalled; /* copy of USB_STALL */
    bool address_set;
    uint32_t data_due;       /* bytes the host still has to send for the last request */
    bool refused;            /* the last request: whatever comes for it is dropped */
    uint8_t request, begun;  /* number of the last request, and of the one that the stack works on */
    uint32_t resets;
    uint32_t in_ms[ENDPOINTS];
    uint8_t resends[ENDPOINTS];
    uint32_t frame_ms, resume_ms;
    uint16_t frame;
    bool quiet, resuming;
    bool counting; /* frames were seen since the last bus reset */
} dcd_t;

static dcd_t usb;

static void set_masks(void) {
    USB_MASK(0) = 0x70; /* on: packets, bus reset */
    USB_MASK(1) = 0xF0; /* on: IN packet sent */
    USB_MASK(2) = 0xFF;
}

static void clear_frames(void) {
    USB_FRAME_LO = 0;
    USB_FRAME_HI = 0;
}

bool dcd_init(uint8_t rhport, const tusb_rhport_init_t *rh_init) {
    (void)rhport;
    (void)rh_init;
    usb = (dcd_t){.quiet = true};
    SYSCTRL_CLK_CLS &= ~SYSCTRL_CLK_CLS_BT;
    BT_CLKPLL_EN = 0xFF;
    SYSCTRL_CLK_CLS &= ~SYSCTRL_CLK_CLS_USB;
    soc_delay_us(1); /* the datasheet wants 8 clocks after a gate opens */
    SYSCTRL_HCLK_CON |= SYSCTRL_USB_CLOCK_RADIO;
    USB_CONFIG = 0;
    USB_CONFIG = USB_CONFIG_ON;
    USB_STATUS = 0xFF;
    USB_EMPTY = 0xFF;
    USB_ADDR = 0;
    USB_STALL = 0;
    set_masks();
    return true;
}

bool dcd_deinit(uint8_t rhport) {
    dcd_int_disable(rhport);
    dcd_disconnect(rhport);
    SYSCTRL_CLK_CLS |= SYSCTRL_CLK_CLS_USB;
    return true;
}

void dcd_int_enable(uint8_t rhport) {
    (void)rhport;
    NVIC_ISER = NVIC_USB;
}

void dcd_int_disable(uint8_t rhport) {
    (void)rhport;
    NVIC_ICER = NVIC_USB;
    __asm__ volatile("dsb\n isb" ::: "memory");
}

void dcd_connect(uint8_t rhport) {
    (void)rhport;
    USB_CONFIG = USB_CONFIG_ON;
}

void dcd_disconnect(uint8_t rhport) {
    (void)rhport;
    USB_CLEAR = USB_CLEAR_PROTOCOL;
    clear_frames();
    USB_CONFIG = 0;
}

void dcd_sof_enable(uint8_t rhport, bool en) {
    (void)rhport;
    (void)en;
}

void dcd_remote_wakeup(uint8_t rhport) {
    (void)rhport;
    USB_CONFIG = USB_CONFIG_ON | USB_CONFIG_RESUME; /* usb_dcd_poll ends it */
    usb.resuming = true;
    usb.resume_ms = soc_millis();
}

static void load(uint32_t ep, const uint8_t *data, uint32_t len) {
    for (uint32_t i = 0; i < len; i++) USB_FIFO(ep) = data[i];
    /* The stock app waits here until the host has been told "not yet" once; why is unknown. */
    USB_STATUS = USB_STATUS_NAK;
    bool polled;
    P10_WAIT_UNTIL((USB_STATUS & USB_STATUS_NAK) != 0U, NAK_POLLS, polled);
    (void)polled; /* send in any case */
}

static void trigger(uint32_t ep) {
    usb.in_ms[ep] = soc_millis();
    usb.resends[ep] = 0;
    USB_EMPTY = (uint8_t)(1U << ep);
    USB_TRG = (uint8_t)(1U << ep);
}

/* Sends the next packet of an IN transfer, with the interrupt off. Zero-length packets are reported as sent at once: whether the
 * chip reports them itself is unknown, and nothing depends on when they really go. */
static void send_packet(uint32_t ep, bool in_isr) {
    transfer_t *t = &usb.in[ep];
    const uint32_t left = (uint32_t)t->total - t->done;
    const uint32_t len = left < PACKET ? left : PACKET;
    if (len == 0U) {
        t->active = false;
        USB_TRG = (uint8_t)(0x10U << ep);
        dcd_event_xfer_complete(0, (uint8_t)(ep | TUSB_DIR_IN_MASK), 0, XFER_RESULT_SUCCESS, in_isr);
        return;
    }
    load(ep, &t->buffer[t->done], len);
    t->done = (uint16_t)(t->done + len);
    trigger(ep);
}

/* The first packet of endpoints 1 to 3. The wait in load can take half a millisecond, so the interrupt stays on for it: a request
 * can't wait that long. Until the transfer is active, only a bus reset touches it. */
static void send_first(uint32_t ep, uint8_t *data, uint16_t total) {
    const uint32_t resets = usb.resets;
    const uint16_t len = total < PACKET ? total : (uint16_t)PACKET;
    usb.in[ep].active = false;
    load(ep, data, len);
    dcd_int_disable(0);
    if (resets == usb.resets) {
        usb.in[ep] = (transfer_t){.buffer = data, .total = total, .done = len, .active = true};
        trigger(ep);
    }
    dcd_int_enable(0);
}

static void in_done(uint32_t ep) {
    transfer_t *t = &usb.in[ep];
    if (!t->active) return;
    if (t->done < t->total) {
        send_packet(ep, true);
        return;
    }
    t->active = false;
    dcd_event_xfer_complete(0, (uint8_t)(ep | TUSB_DIR_IN_MASK), t->done, XFER_RESULT_SUCCESS, true);
}

/* Moves the held packet into the transfer waiting for it, if both are there. */
static void deliver(uint32_t ep, bool in_isr) {
    transfer_t *t = &usb.out[ep];
    if (!t->active || !usb.holding[ep]) return;
    usb.holding[ep] = false;
    const uint32_t room = (uint32_t)t->total - t->done;
    const uint32_t len = usb.held_len[ep] < room ? usb.held_len[ep] : room;
    for (uint32_t i = 0; i < len; i++) t->buffer[t->done + i] = usb.held[ep][i];
    t->done = (uint16_t)(t->done + len);
    if (usb.held_len[ep] == PACKET && t->done < t->total) return; /* more to come */
    t->active = false;
    dcd_event_xfer_complete(0, (uint8_t)ep, t->done, XFER_RESULT_SUCCESS, in_isr);
}

/* All of it is read, or the rest would be taken for the start of the next one. */
static void take_packet(uint32_t ep, uint32_t len) {
    const uint32_t keep = len < PACKET ? len : PACKET;
    if (ep == 0U) trace_taken(len);
    for (uint32_t i = 0; i < keep; i++) usb.held[ep][i] = USB_FIFO(ep);
    for (uint32_t i = keep; i < len; i++) (void)USB_FIFO(ep);
    usb.held_len[ep] = (uint8_t)keep;
    usb.holding[ep] = true;
    deliver(ep, true);
}

/* Drops what comes for endpoint 0 until the bus is quiet. */
static void flush_control(void) {
    uint32_t quiet = 0;
    for (uint32_t i = 0; i < FLUSH_POLLS && quiet < QUIET_POLLS; i++) {
        const uint32_t len = USB_LENGTH(0);
        for (uint32_t n = 0; n < len; n++) (void)USB_FIFO(0);
        quiet = len != 0U ? 0U : quiet + 1U;
    }
    USB_STATUS = 0x01;
}

static void stall_control(void) {
    usb.stalled |= 1U;
    USB_STALL = usb.stalled;
    /* cppcheck-suppress knownConditionTrueFalse ; only the console image can choose */
    if ((refuse_way() & REFUSE_NO_TRIGGER) == 0U) USB_TRG = 0x10;
}

/* The host gets an error for its request. Until it has that, it sends no other one, so all that comes is dropped, also what was
 * on its way when the stall was set. */
static void refuse_request(void) {
    /* cppcheck-suppress knownConditionTrueFalse ; only the console image can choose */
    if ((refuse_way() & REFUSE_STALL_FIRST) == 0U) flush_control();
    usb.data_due = 0;
    usb.refused = true;
    usb.holding[0] = false;
    usb.in[0].active = false;
    usb.request++; /* what the stack still does for the last one is void */
    stall_control();
    flush_control();
}

/* Takes the data for a request, once it's all there. */
static void take_control(void) {
    const uint32_t there = USB_LENGTH(0);
    if (there < usb.data_due) return; /* its own interrupt will come */
    if (there > usb.data_due) {       /* never deliver what may be wrong */
        refuse_request();
        return;
    }
    const uint32_t len = usb.data_due;
    usb.data_due = 0;
    take_packet(0, len);
}

/* A packet on endpoint 0 is complete, and not a request. */
static void on_control_data(void) {
    if (usb.data_due != 0U) take_control();
    else if (usb.refused) flush_control();
}

/* Returns false if it was refused; the stack doesn't get to know such a request. */
static bool read_request(uint8_t *setup) {
    const uint32_t len = USB_LENGTH(0);
    for (uint32_t i = 0; i < SETUP_SIZE; i++) setup[i] = USB_FIFO(0);
    trace_setup(setup, len);
    usb.out[0].active = false;
    usb.holding[0] = false;
    usb.refused = false;
    usb.stalled &= 0xFEU; /* a new request ends the stall of the last one */
    USB_STALL = usb.stalled;
    const uint32_t bytes = setup[6] | ((uint32_t)setup[7] << 8);
    usb.data_due = (setup[0] & TUSB_DIR_IN_MASK) != 0U ? 0U : bytes;
    const bool possible = len >= SETUP_SIZE && (setup[0] & 0x60U) != 0x60U && (setup[0] & 0x1FU) <= 3U; /* else it isn't a request */
    if (!possible || usb.data_due > REQUEST_MAX) {
        refuse_request();
        return false;
    }
    if (usb.data_due == 0U || len < SETUP_SIZE + usb.data_due) return true; /* the data's own interrupt will take it */
    /* All there already. Its flag was cleared with the request's, or comes in a moment. */
    bool flag;
    P10_WAIT_UNTIL((USB_STATUS & 1U) != 0U, FLAG_POLLS, flag);
    if (flag) USB_STATUS = 0x01;
    take_control();
    return !usb.refused;
}

static void on_setup(const uint8_t *setup) {
    if (!P10_ASSERT(setup != NULL)) return;
    usb.in[0].active = false;
    usb.request++;
    dcd_event_setup_received_tagid(0, setup, usb.request, true);
}

/* After a packet: clearing its flag may have cleared that of a request that came just now. That one's other flag is still set, but
 * doesn't interrupt. True if so; a request that is still coming in will interrupt by itself. */
static bool missed_request(void) {
    if ((USB_STATUS & USB_STATUS_SETUP) == 0U) return false;
    bool coming;
    P10_WAIT_UNTIL((USB_STATUS & 1U) != 0U, SETUP_POLLS, coming);
    return !coming && USB_LENGTH(0) >= SETUP_SIZE;
}

static void on_reset(void) {
    usb = (dcd_t){.frame_ms = soc_millis(), .resets = usb.resets + 1U, .request = (uint8_t)(usb.request + 1U)};
    USB_CONFIG = USB_CONFIG_ON; /* ends a wake-up signal */
    USB_CLEAR = USB_CLEAR_PROTOCOL;
    clear_frames();
    USB_STATUS = 0xFF;
    USB_EMPTY = 0xFF;
    USB_ADDR = 0;
    USB_STALL = 0;
    set_masks();
    dcd_event_bus_reset(0, TUSB_SPEED_FULL, true);
}

static void on_control_flag(void) {
    uint8_t setup[SETUP_SIZE];
    USB_STATUS = 0x01;
    on_control_data();
    if (!missed_request()) return;
    USB_STATUS = USB_STATUS_SETUP;
    if (read_request(setup)) on_setup(setup);
}

static void on_in_done(uint32_t empty, bool request) {
    USB_EMPTY = (uint8_t)(empty & 0x0FU);
    /* A new request ends an unfinished reply. A finished one is reported before it, or it would count for the new one. */
    if (request && usb.in[0].done < usb.in[0].total) usb.in[0].active = false;
    for (uint32_t ep = 0; ep < ENDPOINTS; ep++) {
        if ((empty & (1U << ep)) != 0U) in_done(ep);
    }
}

static void handle(void) {
    uint8_t setup[SETUP_SIZE];
    const uint32_t status = USB_STATUS;
    bool accepted = false;
    const bool request = (status & (USB_STATUS_RESET | USB_STATUS_SETUP | 1U)) == (USB_STATUS_SETUP | 1U);
    if (request) {
        USB_STATUS = USB_STATUS_SETUP | 1U;
        accepted = read_request(setup);
    }
    const uint32_t empty = USB_EMPTY;
    trace_registers(status, empty);
    if ((status & USB_STATUS_RESET) != 0U) {
        on_reset();
        return;
    }
    USB_STATUS = 0xE0;
    if ((empty & 0x0FU) != 0U) on_in_done(empty, request);
    if ((status & 1U) != 0U && usb.address_set) { /* the reply to "set address" is out: stop answering address 0 */
        USB_ADDR |= USB_ADDR_ONLY;
        usb.address_set = false;
    }
    if (accepted) on_setup(setup);
    if (!request && (status & 1U) != 0U) on_control_flag();
    for (uint32_t ep = 1; ep < ENDPOINTS; ep++) {
        if ((status & (1U << ep)) == 0U) continue;
        USB_STATUS = (uint8_t)(1U << ep);
        take_packet(ep, USB_LENGTH(ep));
    }
}

void dcd_int_handler(uint8_t rhport) {
    (void)rhport;
    trace_begin();
    handle();
    trace_end();
}

void usb_irq_handler(void) {
    dcd_int_handler(0);
}

bool dcd_edpt0_setup_begin(uint8_t rhport, uint8_t setup_tagid) {
    (void)rhport;
    usb.begun = setup_tagid;
    return setup_tagid == usb.request;
}

void dcd_set_address(uint8_t rhport, uint8_t dev_addr) {
    USB_ADDR = dev_addr; /* before the reply, as in the stock app */
    usb.address_set = true;
    (void)dcd_edpt_xfer(rhport, TUSB_DIR_IN_MASK, NULL, 0, false);
}

bool dcd_edpt_open(uint8_t rhport, const tusb_desc_endpoint_t *desc_ep) {
    (void)rhport;
    const uint32_t ep = tu_edpt_number(desc_ep->bEndpointAddress);
    if (ep == 0U || ep >= ENDPOINTS || desc_ep->bmAttributes.xfer == TUSB_XFER_ISOCHRONOUS) return false;
    if (tu_edpt_packet_size(desc_ep) > PACKET) return false;
    if (tu_edpt_dir(desc_ep->bEndpointAddress) == TUSB_DIR_IN) usb.in[ep].active = false;
    else usb.out[ep].active = false;
    return true;
}

void dcd_edpt_close_all(uint8_t rhport) {
    (void)rhport;
    for (uint32_t ep = 1; ep < ENDPOINTS; ep++) {
        usb.in[ep].active = false;
        usb.out[ep].active = false;
        usb.holding[ep] = false;
    }
}

bool dcd_edpt_xfer(uint8_t rhport, uint8_t ep_addr, uint8_t *buffer, uint16_t total_bytes, bool is_isr) {
    (void)rhport;
    const uint32_t ep = tu_edpt_number(ep_addr);
    if (!P10_ASSERT(ep < ENDPOINTS && (buffer != NULL || total_bytes == 0U))) return false;
    const bool in = tu_edpt_dir(ep_addr) == TUSB_DIR_IN;
    if (in && ep != 0U && total_bytes != 0U && !is_isr) {
        send_first(ep, buffer, total_bytes);
        return true;
    }
    /* The host's empty packet after a reply: the chip doesn't tell when it comes, and nothing needs it. The next request may already
     * be here, with data that must not be taken for it. */
    if (!in && ep == 0U && total_bytes == 0U) return true;
    transfer_t *t = in ? &usb.in[ep] : &usb.out[ep];
    if (!is_isr) dcd_int_disable(0);
    if (ep != 0U || usb.begun == usb.request) { /* else it belongs to a request that the host has given up */
        *t = (transfer_t){.buffer = buffer, .total = total_bytes, .active = true};
        if (in) send_packet(ep, is_isr);
        else deliver(ep, is_isr);
    }
    if (!is_isr) dcd_int_enable(0);
    return true;
}

static uint8_t stall_bit(uint8_t ep_addr) {
    const uint32_t ep = tu_edpt_number(ep_addr);
    if (ep == 0U) return 1;
    return (uint8_t)(1U << (2U * ep - (tu_edpt_dir(ep_addr) == TUSB_DIR_IN ? 1U : 0U)));
}

void dcd_edpt_stall(uint8_t rhport, uint8_t ep_addr) {
    (void)rhport;
    const uint32_t ep = tu_edpt_number(ep_addr);
    dcd_int_disable(0);
    if (ep == 0U && usb.begun != usb.request) { /* for a request that the host has given up */
        dcd_int_enable(0);
        return;
    }
    usb.stalled |= stall_bit(ep_addr);
    USB_STALL = usb.stalled;
    if (ep > 0U && ep < ENDPOINTS) { /* the stack expects a stall to drop the transfer */
        if (tu_edpt_dir(ep_addr) == TUSB_DIR_IN) usb.in[ep].active = false;
        else usb.out[ep].active = usb.holding[ep] = false;
    }
    if (ep_addr == TUSB_DIR_IN_MASK) stall_control(); /* the stack stalls both directions of 0: act once */
    dcd_int_enable(0);
}

void dcd_edpt_clear_stall(uint8_t rhport, uint8_t ep_addr) {
    (void)rhport;
    const uint8_t bit = stall_bit(ep_addr);
    dcd_int_disable(0);
    usb.stalled &= (uint8_t)~bit;
    USB_STALL = usb.stalled;
    dcd_int_enable(0);
    USB_CLEAR = (uint8_t)(bit >> 1); /* same order, without endpoint 0; probably also restarts the data toggle */
}

bool dcd_edpt_iso_alloc(uint8_t rhport, uint8_t ep_addr, uint16_t largest_packet_size) {
    (void)rhport;
    (void)ep_addr;
    (void)largest_packet_size;
    return false;
}

bool dcd_edpt_iso_activate(uint8_t rhport, const tusb_desc_endpoint_t *desc_ep) {
    (void)rhport;
    (void)desc_ep;
    return false;
}

/* The frame counter stops when the host sleeps or goes away; the stock app watches it for the same reason. */
static void watch_frames(uint32_t now_ms) {
    const uint16_t frame = (uint16_t)(USB_FRAME_LO | ((uint32_t)USB_FRAME_HI << 8));
    if (frame != usb.frame) {
        usb.frame = frame;
        usb.frame_ms = now_ms;
        usb.counting = true;
        if (usb.quiet) dcd_event_bus_signal(0, DCD_EVENT_RESUME, false);
        usb.quiet = false;
    } else if (usb.counting && !usb.quiet && now_ms - usb.frame_ms > QUIET_MS) {
        usb.quiet = true;
        dcd_event_bus_signal(0, DCD_EVENT_SUSPEND, false);
    }
}

void usb_dcd_poll(void) {
    dcd_int_disable(0);
    const uint32_t now_ms = soc_millis(); /* no older than any time the interrupt has stored */
    watch_frames(now_ms);
    if (usb.resuming && now_ms - usb.resume_ms >= RESUME_MS) {
        USB_CONFIG = USB_CONFIG_ON;
        usb.resuming = false;
    }
    /* The stock app sometimes finds a packet stuck, and asks again. */
    for (uint32_t ep = 1; ep < ENDPOINTS; ep++) {
        if (!usb.in[ep].active || usb.quiet || usb.resends[ep] >= RESENDS) continue;
        if (now_ms - usb.in_ms[ep] < RESEND_MS) continue;
        usb.in_ms[ep] = now_ms;
        usb.resends[ep]++;
        USB_TRG = (uint8_t)(1U << ep);
    }
    dcd_int_enable(0);
}
