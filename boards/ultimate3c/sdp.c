#include "sdp.h"

#include <stdbool.h>
#include <stddef.h>

#include "p10.h"

/* SDP data element headers: type and size. */
#define U8 0x08
#define U16 0x09
#define U32 0x0A
#define UUID16 0x19
#define TEXT 0x25
#define TEXT16 0x26
#define BOOL 0x28
#define SEQ 0x35
#define SEQ16 0x36
#define PROTOCOL_L2CAP UUID16, 0x01, 0x00
#define PROTOCOL_HID UUID16, 0x00, 0x11
#define SERVICE_HID UUID16, 0x11, 0x24
#define SERVICE_PNP UUID16, 0x12, 0x00
#define PUBLIC_BROWSE UUID16, 0x10, 0x02
#define ATTR(id) U16, ((id) >> 8), ((id) & 0xFF)

typedef struct {
    uint8_t *out;
    uint32_t size, len;
    bool full;
} writer_t;

static void put(writer_t *w, const uint8_t *data, uint32_t len) {
    if (w->size - w->len < len) {
        w->full = true;
        return;
    }
    for (uint32_t i = 0; i < len; i++) w->out[w->len++] = data[i];
}

static void put_be16(writer_t *w, uint32_t v) {
    const uint8_t bytes[2] = {(uint8_t)((v >> 8) & 0xFFU), (uint8_t)(v & 0xFFU)};
    put(w, bytes, sizeof(bytes));
}

static void put_attr_u16(writer_t *w, uint32_t attribute, uint32_t value) {
    const uint8_t type = U16;
    put(w, &type, 1);
    put_be16(w, attribute);
    put(w, &type, 1);
    put_be16(w, value);
}

/* Fills in the 16-bit length of the sequence whose length field is at "at". */
static void close_list(writer_t *w, uint32_t at) {
    const uint32_t len = w->len - at - 2U;
    if (w->full) return;
    w->out[at] = (uint8_t)(len >> 8);
    w->out[at + 1U] = (uint8_t)(len & 0xFFU);
}

static void put_hid_record(writer_t *w, const mode_identity_t *id) {
    static const uint8_t start[] = {
        4, 0x00, 0x11, 0x01, 0x00, 0x10, 0x02, 0x11, 0x24, /* UUIDs in the record, for the radio's search */
        0x00, 0x01, 0x00, 0x01, SEQ16};                    /* handle */
    static const uint8_t common[] = {
        ATTR(0x0000), U32, 0x00, 0x01, 0x00, 0x01,
        ATTR(0x0001), SEQ, 3, SERVICE_HID,
        ATTR(0x0004), SEQ, 13, SEQ, 6, PROTOCOL_L2CAP, U16, 0x00, 0x11, SEQ, 3, PROTOCOL_HID, /* control */
        ATTR(0x0005), SEQ, 3, PUBLIC_BROWSE,
        ATTR(0x0006), SEQ, 9, U16, 0x65, 0x6E, U16, 0x00, 0x6A, U16, 0x01, 0x00, /* English, UTF-8 */
        ATTR(0x0009), SEQ, 8, SEQ, 6, SERVICE_HID, U16, 0x01, 0x00,
        ATTR(0x000D), SEQ, 15, SEQ, 13, SEQ, 6, PROTOCOL_L2CAP, U16, 0x00, 0x13, SEQ, 3, PROTOCOL_HID, /* interrupt */
        ATTR(0x0100), TEXT};
    static const uint8_t flags[] = {
        ATTR(0x0201), U16, 0x01, 0x11, /* HID 1.11 */
        ATTR(0x0202), U8, 0x08,        /* gamepad */
        ATTR(0x0203), U8, 0x00,        /* no country */
        ATTR(0x0204), BOOL, 1,         /* virtual cable: one host at a time */
        ATTR(0x0205), BOOL, 1,         /* the pad reconnects by itself */
        ATTR(0x0206)};
    static const uint8_t end[] = {
        ATTR(0x0207), SEQ, 8, SEQ, 6, U16, 0x04, 0x09, U16, 0x01, 0x00,
        ATTR(0x0209), BOOL, 1,         /* battery powered */
        ATTR(0x020A), BOOL, 1,         /* may wake the host */
        ATTR(0x020B), U16, 0x01, 0x00,
        ATTR(0x020C), U16, 0x0C, 0x80, /* supervision timeout 2 s */
        ATTR(0x020D), BOOL, 0,         /* not always connectable */
        ATTR(0x020E), BOOL, 0};        /* no boot protocol */
    put(w, start, sizeof(start));
    const uint32_t list = w->len;
    put_be16(w, 0);
    put(w, common, sizeof(common));
    uint32_t name_len = 0;
    while (name_len < 31U && id->name[name_len] != '\0') name_len++;
    const uint8_t name_len8 = (uint8_t)name_len;
    put(w, &name_len8, 1);
    put(w, (const uint8_t *)id->name, name_len);
    put(w, flags, sizeof(flags));
    /* Descriptor list: a sequence of (type 0x22, descriptor), all lengths 16-bit. */
    const uint8_t descriptor[] = {SEQ16, 0, 0, SEQ16, 0, 0, U8, 0x22, TEXT16};
    const uint32_t at = w->len;
    put(w, descriptor, sizeof(descriptor));
    put_be16(w, id->hid_len);
    put(w, id->hid, id->hid_len);
    close_list(w, at + 1U);
    close_list(w, at + 4U);
    put(w, end, sizeof(end));
    close_list(w, list);
}

static void put_pnp_record(writer_t *w, const mode_identity_t *id) {
    static const uint8_t start[] = {4, 0x01, 0x00, 0x10, 0x02, 0x12, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, SEQ16};
    static const uint8_t common[] = {
        ATTR(0x0000), U32, 0x00, 0x01, 0x00, 0x00,
        ATTR(0x0001), SEQ, 3, SERVICE_PNP,
        ATTR(0x0004), SEQ, 13, SEQ, 6, PROTOCOL_L2CAP, U16, 0x00, 0x01, SEQ, 3, UUID16, 0x00, 0x01, /* SDP */
        ATTR(0x0005), SEQ, 3, PUBLIC_BROWSE,
        ATTR(0x0009), SEQ, 8, SEQ, 6, SERVICE_PNP, U16, 0x01, 0x03,
        ATTR(0x0200), U16, 0x01, 0x03}; /* Device ID 1.3 */
    static const uint8_t end[] = {ATTR(0x0204), BOOL, 1, ATTR(0x0205), U16, 0x00, 0x02}; /* the IDs are USB-IF ones */
    put(w, start, sizeof(start));
    const uint32_t list = w->len;
    put_be16(w, 0);
    put(w, common, sizeof(common));
    put_attr_u16(w, 0x0201, id->vid);
    put_attr_u16(w, 0x0202, id->pid);
    put_attr_u16(w, 0x0203, id->version);
    put(w, end, sizeof(end));
    close_list(w, list);
}

uint32_t sdp_build(const mode_identity_t *id, uint8_t *out, uint32_t size) {
    if (!P10_ASSERT(id != NULL && id->hid != NULL && id->name != NULL && out != NULL)) return 0;
    writer_t w = {out, size, 0, false};
    put_hid_record(&w, id);
    put_pnp_record(&w, id);
    /* The radio reads on until a record without UUIDs. Behind ours are probably the leftovers of its own longer
     * default. An even length, as the only odd one tried failed. */
    const uint8_t end[2] = {0, 0};
    put(&w, end, 2U - (w.len & 1U));
    return w.full ? 0U : w.len;
}
