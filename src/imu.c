#include "imu.h"

#include <stddef.h>

#include "i2c.h"
#include "p10.h"

#define START_MS 150U /* the stock app too looks only over 0.1 s after power-on */
#define AGAIN_MS 500U   /* between two searches */
#define SILENT_READS 250U /* without a sample before it is set up anew: 1 s over USB, 2 s over Bluetooth */
#define SAMPLE_SIZE 12U
#define STILL_SAMPLES 128U
#define STILL_SPREAD 40 /* about 2.4 degrees/s */
#define STILL_ACCEL 100 /* 0.024 g */
#define BIAS_STEP 32    /* 2 degrees/s */
#define DOUBTS_MAX 8U   /* 4 s over USB, 8 s over Bluetooth */
#define BIAS_MAX 400    /* a larger steady reading is a real turn */

/* Sets the bits in mask to value, then waits. */
typedef struct {
    uint8_t reg, mask, value, wait_ms;
} step_t;

typedef struct {
    uint8_t device, id_reg, id[2];
    uint8_t data_reg;
    uint8_t temp_reg; /* from the public drivers; 0 = not known */
    bool high_first, gyro_first, turned; /* turned: X and Y are swapped as in the stock app */
    uint8_t steps;
    step_t step[13];
} sensor_t;

/* Ranges: 8 g and 2000 degrees/s. Values from docs/analysis/imu-rumble.md section 4, without the QMI8658's
 * 2.2 s self-calibration and the ICM-42670's reload of its factory data, which its reset also does. */
static const sensor_t sensors[] = {
    {0x68, 0x00, {0xD1, 0xD1}, 0x0C, 0x20, false, true, false, 7, /* BMI160 */
     {{0x7E, 0xFF, 0xB6, 100}, {0x7E, 0xFF, 0x11, 10}, {0x7E, 0xFF, 0x15, 100}, {0x42, 0x0F, 0x0C, 1},
      {0x40, 0x0F, 0x0A, 1}, {0x43, 0x07, 0x00, 1}, {0x41, 0x0F, 0x08, 1}}},
    {0x68, 0x75, {0x38, 0x3A}, 0x1F, 0x1D, true, false, true, 13, /* ICM-40607 */
     {{0x76, 0xFF, 0, 1}, {0x11, 0xFF, 1, 100}, {0x50, 0xE7, 0x26, 1}, {0x4F, 0xE7, 0x06, 1}, {0x76, 0xFF, 4, 1},
      {0x10, 0xFF, 0x0D, 1}, {0x12, 0xFF, 1, 1}, {0x76, 0xFF, 0, 1}, {0x4E, 0x0C, 0x0C, 10}, {0x76, 0xFF, 4, 1},
      {0x10, 0xFF, 0x2A, 10}, {0x76, 0xFF, 0, 1}, {0x4E, 0x03, 0x03, 100}}},
    {0x68, 0x75, {0x67, 0x63}, 0x0B, 0x09, true, false, true, 6, /* ICM-42670-P */
     {{0x79, 0xFF, 0, 1}, {0x02, 0xFF, 0x10, 20}, {0x28, 0x01, 0x01, 1}, {0x21, 0x6F, 0x27, 1}, {0x20, 0x6F, 0x07, 1},
      {0x1F, 0x0F, 0x0F, 70}}},
    {0x6B, 0x00, {0x05, 0x05}, 0x35, 0x33, false, false, true, 9, /* QMI8658 */
     {{0x60, 0xFF, 0xB0, 20}, {0x02, 0xFF, 0x78, 1}, {0x08, 0xFF, 0, 1}, {0x09, 0xFF, 0xC0, 1}, {0x03, 0xFF, 0x24, 1},
      {0x06, 0x01, 0, 1}, {0x04, 0xFF, 0x74, 1}, {0x06, 0x10, 0, 1}, {0x08, 0xFF, 3, 10}}},
    {0x68, 0x72, {0x86, 0x86}, 0x03, 0, false, false, true, 4, /* unknown part with ID 0x86 */
     {{0x7F, 0xFF, 0x04, 90}, {0x0C, 0xFF, 0x25, 90}, {0x0D, 0xFF, 0x15, 90}, {0x0F, 0xFF, 0x0F, 90}}},
};
#define SENSORS ((uint8_t)(sizeof(sensors) / sizeof(sensors[0])))
/* The 3C's part was sometimes not found (2026-12-30). So it is also looked for at the other address, should its address pin float. */
#define LAST_TYPE (SENSORS - 1U)
#define OTHER_ADDRESS 0x69U
#define PROBES (SENSORS + 1U)
#define FIRST_ADDRESS_PROBES 0x17U /* all but the QMI8658's and the last */
#define ANY_PROBE 0x3FU
#define RESCUED 0x20U
#define ADDRESSES 112U /* 0x08 to 0x77: tried one by one if no probe is answered */
#define ADDRESS_FIRST 0x08U

void imu_init(imu_t *u, uint32_t now_ms) {
    if (!P10_ASSERT(u != NULL)) return;
    *u = (imu_t){.next_ms = now_ms + START_MS};
    i2c_init();
}

/* Never gives up: after power-on a sensor may need longer than we do, or hold the bus. */
static void look_again(imu_t *u, uint32_t now_ms) {
    u->state = IMU_LOOKING;
    u->begun = false;
    u->probe = 0;
    u->silent = 0;
    u->next_ms = now_ms + AGAIN_MS;
    i2c_init();
}

/* Reads one byte. False = nobody answered, as far as one can tell. */
static bool answers(uint8_t device, uint8_t reg, uint8_t *value) {
    return i2c_read(device, reg, value, 1) && *value != 0xFFU && *value != I2C_UNTOUCHED;
}

/* Does anything at all answer? Only to be shown, and only tried once: the set-up is for known parts. */
static void look_anywhere(imu_t *u, uint32_t now_ms) {
    const uint32_t address = ADDRESS_FIRST + u->probe - PROBES;
    uint8_t value = 0;
    if (!u->rescued && answers((uint8_t)address, 0, &value)) u->other = (uint8_t)address;
    u->next_ms = now_ms + 2U;
    if (!u->rescued && ++u->probe < PROBES + ADDRESSES) return;
    i2c_rescue();
    u->rescued = true;
    look_again(u, now_ms);
}

static void look(imu_t *u, uint32_t now_ms) {
    if (u->probe >= PROBES) {
        look_anywhere(u, now_ms);
        return;
    }
    const uint32_t type = u->probe < SENSORS ? u->probe : LAST_TYPE;
    const sensor_t *s = &sensors[type];
    uint8_t id = 0;
    if (u->probe == 0U) {
        u->seen = (uint8_t)(i2c_lines() << 6);
        u->other = u->rescued ? u->other : 0U;
    }
    u->type = (uint8_t)type;
    u->device = u->probe < SENSORS ? s->device : OTHER_ADDRESS;
    const bool answered = answers(u->device, s->id_reg, &id);
    if (answered) u->seen |= (uint8_t)(1U << u->probe);
    if (u->probe == LAST_TYPE || (answered && type == LAST_TYPE)) u->id = id;
    if (answered && (id == s->id[0] || id == s->id[1])) {
        if (u->rescued) u->seen |= RESCUED;
        u->state = IMU_SETTING_UP;
        u->step = 0;
        return;
    }
    u->next_ms = now_ms + 2U;
    if (++u->probe < PROBES || (u->seen & ANY_PROBE) == 0U) return;
    /* It answers, but with no ID we know. Register 0x7F may choose a register bank, as in related parts: write what the set-up does. */
    if ((u->seen & FIRST_ADDRESS_PROBES) != 0U) {
        const sensor_t *last = &sensors[LAST_TYPE];
        const bool written = i2c_write(last->device, last->step[0].reg, last->step[0].value);
        (void)written; /* the next search shows it */
    }
    look_again(u, now_ms);
}

static void set_up(imu_t *u, uint32_t now_ms) {
    const sensor_t *s = &sensors[u->type];
    if (u->step >= s->steps) { /* only now, as the last step has a wait too. The samples show whether it worked */
        i2c_speed(I2C_SAMPLES);
        u->state = IMU_READY;
        return;
    }
    const step_t *step = &s->step[u->step];
    uint8_t value = 0;
    if (step->mask != 0xFFU && !answers(u->device, step->reg, &value)) {
        look_again(u, now_ms);
        return;
    }
    value = (uint8_t)((value & ~(uint32_t)step->mask) | step->value);
    if (!i2c_write(u->device, step->reg, value)) {
        look_again(u, now_ms);
        return;
    }
    u->next_ms = now_ms + step->wait_ms + 1U;
    u->step++;
}

void imu_task(imu_t *u, uint32_t now_ms) {
    if (!P10_ASSERT(u != NULL) || (int32_t)(now_ms - u->next_ms) < 0) return;
    if (u->state == IMU_LOOKING) look(u, now_ms);
    else if (u->state == IMU_SETTING_UP) set_up(u, now_ms);
    else if (u->silent >= SILENT_READS) look_again(u, now_ms); /* it may have lost its set-up */
}

static int16_t limit16(int32_t v) {
    if (v > INT16_MAX) return INT16_MAX;
    return v < INT16_MIN ? INT16_MIN : (int16_t)v;
}

static bool near_bias(const imu_t *u, const int32_t mean[3]) {
    bool near = true;
    for (uint32_t i = 0; i < 3U; i++) near = near && mean[i] - u->bias[i] <= BIAS_STEP && u->bias[i] - mean[i] <= BIAS_STEP;
    return near;
}

/* When neither sensor changes for a while the pad is lying still, so the gyro's average is its offset. A slow, steady
 * turn looks the same: once an offset is known, a very different one must come up many times in a row. */
static void track_bias(imu_t *u, const int16_t *gyro, const int16_t *accel) {
    bool still = true;
    for (uint32_t i = 0; i < 6U; i++) {
        const int16_t v = i < 3U ? gyro[i] : accel[i - 3U];
        if (u->samples == 0U || v < u->low[i]) u->low[i] = v;
        if (u->samples == 0U || v > u->high[i]) u->high[i] = v;
        still = still && u->high[i] - u->low[i] <= (i < 3U ? STILL_SPREAD : STILL_ACCEL);
        if (i >= 3U) continue;
        u->sum[i] = (u->samples == 0U ? 0 : u->sum[i]) + v;
        still = still && v < BIAS_MAX && v > -BIAS_MAX;
    }
    u->samples++;
    if (still && u->samples < STILL_SAMPLES) return;
    u->samples = 0;
    if (!still) {
        u->doubts = 0;
        return;
    }
    const int32_t mean[3] = {u->sum[0] / (int32_t)STILL_SAMPLES, u->sum[1] / (int32_t)STILL_SAMPLES, u->sum[2] / (int32_t)STILL_SAMPLES};
    if (u->found && !near_bias(u, mean) && ++u->doubts < DOUBTS_MAX) return;
    u->doubts = 0;
    u->found = true;
    for (uint32_t i = 0; i < 3U; i++) u->bias[i] = (int16_t)mean[i];
}

/* Before its first sample the 3C's sensor gives INT16_MIN; if it doesn't answer, all bits are set. All 0 can't be real either: there is always gravity. */
static bool is_sample(const int16_t *accel) {
    const bool same = accel[0] == accel[1] && accel[0] == accel[2];
    return !(same && (accel[0] == INT16_MIN || accel[0] == 0 || accel[0] == -1));
}

void imu_begin(imu_t *u) {
    if (!P10_ASSERT(u != NULL) || u->state != IMU_READY || u->begun) return;
    u->begun = true;
    i2c_read_begin(u->device, sensors[u->type].data_reg, SAMPLE_SIZE);
}

void imu_read(imu_t *u, motion_t *out) {
    uint8_t d[SAMPLE_SIZE];
    int16_t v[2][3];
    if (!P10_ASSERT(u != NULL && out != NULL) || u->state != IMU_READY) return;
    const sensor_t *s = &sensors[u->type];
    if (u->silent < SILENT_READS) u->silent++;
    imu_begin(u);
    u->begun = false;
    if (!i2c_read_end(d, sizeof(d))) return;
    for (uint32_t i = 0; i < 6U; i++) {
        const uint32_t low = d[2U * i + (s->high_first ? 1U : 0U)];
        const uint32_t high = d[2U * i + (s->high_first ? 0U : 1U)];
        v[i / 3U][i % 3U] = (int16_t)(uint16_t)(low | (high << 8));
    }
    const int16_t *a = v[s->gyro_first ? 1 : 0];
    const int16_t *g = v[s->gyro_first ? 0 : 1];
    if (!is_sample(a)) return;
    u->silent = 0;
    track_bias(u, g, a);
    const int32_t gyro[3] = {g[0] - u->bias[0], g[1] - u->bias[1], g[2] - u->bias[2]};
    out->accel[0] = s->turned ? a[1] : a[0];
    out->accel[1] = s->turned ? limit16(-(int32_t)a[0]) : a[1];
    out->accel[2] = a[2];
    out->gyro[0] = limit16(s->turned ? gyro[1] : gyro[0]);
    out->gyro[1] = limit16(s->turned ? -gyro[0] : gyro[1]);
    out->gyro[2] = limit16(gyro[2]);
}

int16_t imu_temperature(const imu_t *u) {
    uint8_t d[2];
    if (!P10_ASSERT(u != NULL)) return 0;
    const sensor_t *s = &sensors[u->type];
    if (u->state != IMU_READY || s->temp_reg == 0U) return (int16_t)(uint16_t)(((uint32_t)(u->other != 0U ? u->other : u->id) << 8) | u->seen);
    if (!i2c_read(u->device, s->temp_reg, d, sizeof(d))) return 0;
    const uint32_t low = d[s->high_first ? 1 : 0];
    const uint32_t high = d[s->high_first ? 0 : 1];
    return (int16_t)(uint16_t)(low | (high << 8));
}
