#include "air.h"

#include <stddef.h>

#include "bytes.h"
#include "p10.h"

/* First byte: version of the protocol and kind of packet. Pad and adapter need the same version. */
#define VERSION 0x10U
#define KIND_INPUT (VERSION | 1U)
#define KIND_PAIR (VERSION | 2U)
#define KIND_STATUS (VERSION | 3U)
#define KIND_OFFER (VERSION | 4U)
#define FLAG_USB_POWER 1U /* input */
#define FLAG_AWAKE 1U     /* status */
#define FLAG_LIGHTS 2U
#define BUTTONS_SENT (PAD_BIT(PAD_STAR) - 1U) /* Star and Pair are the pad's own */
#define CHANNELS_IN_BAND 40U
#define CHANNEL_STEP 22U /* 44 MHz: neighbours in time are never in the same Wi-Fi channel */
#define LONGEST_RUN 6U   /* the limits for Bluetooth LE's IDs, as the radio is made for those */
#define MOST_CHANGES 24U
#define LEAST_CHANGES 8U

bool air_id_good(uint32_t id) {
    uint32_t changes = 0, run = 1, longest = 1;
    for (uint32_t i = 1; i < 32U; i++) {
        const bool same = (((id >> i) ^ (id >> (i - 1U))) & 1U) == 0U;
        run = same ? run + 1U : 1U;
        if (!same) changes++;
        if (run > longest) longest = run;
    }
    const bool ends_well = (id >> 26) != 0U && (id >> 26) != 0x3FU;
    return ends_well && longest <= LONGEST_RUN && changes >= LEAST_CHANGES && changes <= MOST_CHANGES && id != AIR_PUBLIC_ID;
}

uint32_t air_id_from(uint32_t random) {
    uint32_t id = random;
    for (uint32_t i = 0; i < 1000U && !air_id_good(id); i++) id = id * 1664525U + 1013904223U;
    (void)P10_ASSERT(air_id_good(id));
    return id;
}

uint32_t air_channel(uint32_t id, uint32_t slot) {
    return ((id >> 8) % CHANNELS_IN_BAND + CHANNEL_STEP * (slot % AIR_CHANNELS)) % CHANNELS_IN_BAND;
}

static uint32_t get_u32(const uint8_t *p) {
    return get_u16le(p) | ((uint32_t)get_u16le(&p[2]) << 16);
}

static int16_t get_s16(const uint8_t *p) {
    return (int16_t)get_u16le(p);
}

void air_put_input(uint8_t out[AIR_CALL_SIZE], uint32_t slot, const air_input_t *in) {
    const pad_input_t *p = &in->state.in;
    out[0] = KIND_INPUT;
    out[1] = (uint8_t)slot;
    out[2] = (uint8_t)in->mode;
    out[3] = in->state.usb_power ? FLAG_USB_POWER : 0U;
    out[4] = in->state.battery_percent;
    put_u16(&out[5], p->buttons & 0xFFFFU);
    out[7] = (uint8_t)((p->buttons & BUTTONS_SENT) >> 16);
    put_s16(&out[8], p->lx);
    put_s16(&out[10], p->ly);
    put_s16(&out[12], p->rx);
    put_s16(&out[14], p->ry);
    out[16] = p->lt;
    out[17] = p->rt;
    for (uint32_t i = 0; i < 3U; i++) {
        put_s16(&out[18U + 2U * i], in->state.motion.accel[i]);
        put_s16(&out[24U + 2U * i], in->state.motion.gyro[i]);
    }
}

void air_put_pair(uint8_t out[AIR_CALL_SIZE], uint32_t slot, uint32_t number) {
    fill_bytes(out, 0, AIR_CALL_SIZE);
    out[0] = KIND_PAIR;
    out[1] = (uint8_t)slot;
    put_u32(&out[2], number);
}

bool air_get_input(const uint8_t *data, uint32_t len, uint32_t *slot, air_input_t *out) {
    if (len != AIR_CALL_SIZE || data[0] != KIND_INPUT || data[1] >= AIR_SLOTS || data[2] >= (uint8_t)MODE_COUNT) return false;
    *slot = data[1];
    out->mode = (pad_mode_t)data[2];
    out->state.usb_power = (data[3] & FLAG_USB_POWER) != 0U;
    out->state.battery_percent = data[4];
    out->state.in = (pad_input_t){
        .buttons = (get_u16le(&data[5]) | ((uint32_t)data[7] << 16)) & BUTTONS_SENT,
        .lx = get_s16(&data[8]), .ly = get_s16(&data[10]), .rx = get_s16(&data[12]), .ry = get_s16(&data[14]),
        .lt = data[16], .rt = data[17]};
    for (uint32_t i = 0; i < 3U; i++) {
        out->state.motion.accel[i] = get_s16(&data[18U + 2U * i]);
        out->state.motion.gyro[i] = get_s16(&data[24U + 2U * i]);
    }
    return true;
}

bool air_get_pair(const uint8_t *data, uint32_t len, uint32_t *slot, uint32_t *number) {
    if (len != AIR_CALL_SIZE || data[0] != KIND_PAIR || data[1] >= AIR_SLOTS) return false;
    *slot = data[1];
    *number = get_u32(&data[2]);
    return true;
}

void air_put_status(uint8_t out[AIR_ANSWER_SIZE], const air_status_t *in) {
    out[0] = KIND_STATUS;
    out[1] = (uint8_t)((in->awake ? FLAG_AWAKE : 0U) | (in->lights_set ? FLAG_LIGHTS : 0U));
    out[2] = in->player_lights;
    out[3] = in->outputs;
    out[4] = in->rumble_strong;
    out[5] = in->rumble_weak;
    put_u16(&out[6], in->rumble_ms);
    put_u16(&out[8], 0);
}

void air_put_offer(uint8_t out[AIR_ANSWER_SIZE], uint32_t number, uint32_t id) {
    out[0] = KIND_OFFER;
    put_u32(&out[1], number);
    put_u32(&out[5], id);
    out[9] = 0;
}

bool air_get_status(const uint8_t *data, uint32_t len, air_status_t *out) {
    if (len != AIR_ANSWER_SIZE || data[0] != KIND_STATUS) return false;
    *out = (air_status_t){.awake = (data[1] & FLAG_AWAKE) != 0U, .lights_set = (data[1] & FLAG_LIGHTS) != 0U,
                          .player_lights = data[2], .outputs = data[3], .rumble_strong = data[4], .rumble_weak = data[5],
                          .rumble_ms = get_u16le(&data[6])};
    return true;
}

bool air_get_offer(const uint8_t *data, uint32_t len, uint32_t *number, uint32_t *id) {
    if (len != AIR_ANSWER_SIZE || data[0] != KIND_OFFER) return false;
    *number = get_u32(&data[1]);
    *id = get_u32(&data[5]);
    return air_id_good(*id);
}
