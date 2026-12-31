/* Pad and adapter in a simulated air: two clocks that drift apart, lost packets and channels in use by others. */
#include <stddef.h>

#include "air_dongle.h"
#include "air_pad.h"
#include "check.h"
#include "soc.h"

#define STEP_US 5U
#define BYTE_US 4U /* 2 Mbit/s */
#define FRAME_BYTES 13U /* what the radio adds */
#define SETTLE_US 100U

typedef enum { IDLE, SENDING, LISTENING } what_t;
typedef struct {
    what_t what;
    uint32_t id, channel;
    double from, until;
    uint8_t data[PACKET_MAX];
    uint32_t len;
} radio_t;

static radio_t radio[2]; /* 0: pad, 1: adapter */
static uint32_t me;      /* whose code runs */
static double now;       /* in us */
static double drift = 1.0;
static uint32_t lose_percent, jammed_from, jammed_to;
static uint32_t received[2];
static bool off[2];

static double my_time(void) {
    return me == 0U ? now : now * drift + 123456.0;
}

uint32_t soc_micros(void) {
    return (uint32_t)(uint64_t)my_time();
}

uint32_t soc_millis(void) {
    return (uint32_t)(uint64_t)(my_time() / 1000.0);
}

uint32_t soc_irq_off(void) {
    return 0;
}

void soc_irq_restore(uint32_t saved) {
    (void)saved;
}

void packet_send(uint32_t id, uint32_t channel, const uint8_t *data, uint32_t len) {
    CHECK(radio[me].what == IDLE && len <= PACKET_MAX && channel < 40U);
    radio[me] = (radio_t){.what = SENDING, .id = id, .channel = channel, .from = now + SETTLE_US, .len = len};
    radio[me].until = radio[me].from + BYTE_US * (len + FRAME_BYTES);
    for (uint32_t i = 0; i < len; i++) radio[me].data[i] = data[i];
}

void packet_listen(uint32_t id, uint32_t channel, uint32_t timeout_us) {
    CHECK(radio[me].what == IDLE && timeout_us > 0U && timeout_us <= 32000U && channel < 40U);
    radio[me] = (radio_t){.what = LISTENING, .id = id, .channel = channel, .from = now, .until = now + timeout_us};
}

void packet_stop(void) {
    radio[me].what = IDLE;
}

static void event(uint32_t who, packet_event_t e, const uint8_t *data, uint32_t len) {
    me = who;
    if (e == PACKET_RECEIVED) received[who]++;
    if (who == 0U) air_pad_event(e, data, len);
    else air_dongle_event(e, data, len);
}

/* 0 to 99, always the same series: rand() differs from system to system. */
static uint32_t percent(void) {
    static uint32_t state = 1;
    state = state * 1664525U + 1013904223U;
    return (state >> 16) % 100U;
}

static void finish(uint32_t who) {
    const radio_t r = radio[who];
    const uint32_t other = 1U - who;
    const radio_t *to = &radio[other];
    radio[who].what = IDLE;
    if (r.what == LISTENING) {
        event(who, PACKET_NOTHING, NULL, 0);
        return;
    }
    const bool heard = to->what == LISTENING && to->id == r.id && to->channel == r.channel && to->from <= r.from && !off[who];
    const bool good = percent() >= lose_percent && (r.channel < jammed_from || r.channel >= jammed_to);
    if (heard) {
        radio[other].what = IDLE;
        event(other, good ? PACKET_RECEIVED : PACKET_NOTHING, r.data, r.len);
    }
    event(who, PACKET_SENT, NULL, 0);
}

static void run_us(uint32_t us) {
    static double slot = 1000.0;
    for (uint32_t step = 0; step < us / STEP_US; step++) {
        now += STEP_US;
        if (now >= slot) {
            slot += 1000.0;
            me = 0;
            if (!off[0]) air_pad_slot();
            me = 1;
            if (!off[1]) air_dongle_watch();
        }
        for (uint32_t i = 0; i < 2U; i++) {
            if (radio[i].what != IDLE && now >= radio[i].until) finish(i);
        }
    }
}

static bool pad_linked(void) {
    air_status_t s;
    me = 0;
    return air_pad_status(&s);
}

static bool dongle_linked(void) {
    air_input_t in;
    me = 1;
    return air_dongle_input(&in, 100);
}

static uint32_t ms_until_linked(uint32_t limit) {
    uint32_t ms = 0;
    while (ms < limit && !(pad_linked() && dongle_linked())) {
        run_us(1000);
        ms++;
    }
    return ms;
}

static void start(uint32_t pad_id, uint32_t dongle_id, bool open) {
    me = 0;
    air_pad_start(pad_id, 0x12345678U);
    me = 1;
    air_dongle_start(dongle_id);
    air_dongle_open(open, open ? air_id_from(99) : 0U);
}

static void test_ids(void) {
    CHECK(!air_id_good(0) && !air_id_good(0xFFFFFFFFU) && !air_id_good(0x55555555U) && !air_id_good(AIR_PUBLIC_ID));
    for (uint32_t i = 0; i < 2000U; i++) {
        const uint32_t id = air_id_from(i * 0x01000193U);
        uint64_t seen = 0;
        CHECK(air_id_good(id));
        for (uint32_t s = 0; s < AIR_CHANNELS; s++) {
            const uint32_t next = air_channel(id, s + 1U), here = air_channel(id, s);
            const uint32_t apart = next > here ? next - here : here - next;
            CHECK(here < 40U && apart >= 11U); /* over 20 MHz */
            seen |= 1ULL << here;
        }
        CHECK(__builtin_popcountll(seen) == (int)AIR_CHANNELS);
        CHECK(air_channel(id, AIR_SLOTS) == air_channel(id, 0));
    }
}

static void test_packets(void) {
    const air_input_t in = {.mode = MODE_DS4, .state = {.in = {.buttons = 0x3FFFFFU, .lx = -32767, .ly = 32767, .rx = 1, .ry = -1, .lt = 7, .rt = 255},
                            .motion = {{1, -2, 3}, {-4, 5, -32768}}, .battery_percent = 66, .usb_power = true}};
    air_input_t got = {0};
    uint8_t p[AIR_CALL_SIZE], q[AIR_ANSWER_SIZE];
    uint32_t slot = 0, number = 0, id = 0;
    air_put_input(p, 239, &in);
    CHECK(air_get_input(p, sizeof(p), &slot, &got) && slot == 239U && got.mode == MODE_DS4 && got.state.usb_power);
    CHECK(got.state.in.buttons == in.state.in.buttons && got.state.in.lx == -32767 && got.state.in.ly == 32767 && got.state.in.rx == 1 &&
          got.state.in.ry == -1 && got.state.in.lt == 7U && got.state.in.rt == 255U && got.state.battery_percent == 66U);
    for (uint32_t i = 0; i < 3U; i++) {
        CHECK(got.state.motion.accel[i] == in.state.motion.accel[i] && got.state.motion.gyro[i] == in.state.motion.gyro[i]);
    }
    CHECK(!air_get_input(p, sizeof(p) - 1U, &slot, &got) && !air_get_pair(p, sizeof(p), &slot, &number));
    p[2] = MODE_COUNT;
    CHECK(!air_get_input(p, sizeof(p), &slot, &got));
    p[2] = 0;
    p[0] ^= 0x30U; /* another version */
    CHECK(!air_get_input(p, sizeof(p), &slot, &got));
    const air_status_t status = {true, true, 5, 200, 255, 1, 65535};
    air_status_t back = {0};
    air_put_status(q, &status);
    CHECK(air_get_status(q, sizeof(q), &back) && back.awake && back.lights_set && back.player_lights == 5U && back.outputs == 200U &&
          back.rumble_strong == 255U && back.rumble_weak == 1U && back.rumble_ms == 65535U && !air_get_offer(q, sizeof(q), &number, &id));
    air_put_offer(q, 0xDEADBEEFU, 0);
    CHECK(!air_get_offer(q, sizeof(q), &number, &id)); /* a useless ID */
}

static void test_link(void) {
    const uint32_t id = air_id_from(5);
    uint32_t slowest = 0;
    for (uint32_t i = 0; i < 200U; i++) {
        me = 0;
        air_pad_stop();
        me = 1;
        air_dongle_stop();
        run_us(700000U + 1777U * i); /* longer than the pad waits before it says that the link is lost */
        CHECK(!pad_linked() && !dongle_linked());
        start(id, id, false);
        const uint32_t ms = ms_until_linked(1000);
        slowest = ms > slowest ? ms : slowest;
    }
    (void)printf("slowest start: %u ms\n", slowest);
    CHECK(slowest <= 60U);
    air_input_t in = {.mode = MODE_SWITCH, .state = {.in = {.buttons = PAD_BIT(PAD_A)}}}, got = {0};
    me = 0;
    air_pad_post(&in);
    run_us(2000);
    me = 1;
    CHECK(air_dongle_input(&got, 100) && got.mode == MODE_SWITCH && got.state.in.buttons == PAD_BIT(PAD_A));
    const air_status_t want = {.awake = true, .rumble_strong = 200};
    air_status_t status = {0};
    air_dongle_post(&want);
    run_us(3000);
    me = 0;
    CHECK(air_pad_status(&status) && status.awake && status.rumble_strong == 200U);
}

/* How many of 10,000 packets arrive. */
static uint32_t arrive(uint32_t lost, uint32_t from, uint32_t to) {
    lose_percent = lost;
    jammed_from = from;
    jammed_to = to;
    const uint32_t before = received[1];
    run_us(10000000);
    lose_percent = jammed_from = jammed_to = 0;
    return received[1] - before;
}

static void test_bad_air(void) {
    for (uint32_t i = 0; i < 3U; i++) {
        drift = i == 0U ? 1.0 : i == 1U ? 1.0001 : 0.9999; /* 100 ppm: more than two bad crystals */
        CHECK(ms_until_linked(100) < 100U);
        const uint32_t clean = arrive(0, 0, 0), lossy = arrive(30, 0, 0), wifi = arrive(0, 5, 15);
        (void)printf("of 10000: clean %u, 30%% lost %u, Wi-Fi %u\n", clean, lossy, wifi);
        CHECK(clean >= 9999U && lossy > 6700U && wifi > 7400U);
        CHECK(pad_linked() && dongle_linked());
    }
    drift = 1.0;
}

static void test_out_of_range(void) {
    CHECK(ms_until_linked(100) < 100U);
    off[0] = true;
    run_us(150000);
    CHECK(!dongle_linked());
    run_us(20000000);
    off[0] = false;
    CHECK(ms_until_linked(100) <= 60U);
    off[1] = true; /* unplugged */
    radio[1].what = IDLE;
    run_us(700000);
    CHECK(!pad_linked());
    off[1] = false;
    CHECK(ms_until_linked(200) <= 160U); /* the watch first has to notice */
}

static void test_stuck_radio(void) {
    CHECK(ms_until_linked(100) < 100U);
    radio[0].what = radio[1].what = IDLE; /* both forget to report */
    run_us(300000);
    CHECK(pad_linked() && dongle_linked());
}

static void test_pairing(void) {
    uint32_t pad_id = 0, dongle_id = 0;
    const uint32_t old = air_id_from(5), fresh = air_id_from(99);
    start(0, old, false); /* closed: nothing may happen */
    run_us(2000000);
    CHECK(!pad_linked() && !dongle_linked() && air_pad_pairing());
    start(0, old, true);
    lose_percent = 50; /* also with bad reception */
    const uint32_t ms = ms_until_linked(10000);
    (void)printf("paired after %u ms\n", ms);
    CHECK(ms < 10000U);
    lose_percent = 0;
    me = 0;
    CHECK(air_pad_take_id(&pad_id));
    CHECK(!air_pad_take_id(&pad_id) && !air_pad_pairing()); /* only once */
    me = 1;
    CHECK(air_dongle_take_id(&dongle_id));
    CHECK(!air_dongle_take_id(&dongle_id));
    CHECK(pad_id == fresh && dongle_id == fresh);
    start(fresh, fresh, false);
    CHECK(ms_until_linked(100) <= 60U);
    start(fresh, old, true); /* the pad belongs to another adapter: it is left alone */
    run_us(700000);
    CHECK(!pad_linked() && !dongle_linked());
}

int main(void) {
    test_ids();
    test_packets();
    test_link();
    test_bad_air();
    test_out_of_range();
    test_stuck_radio();
    test_pairing();
    CHECK(asserts_hit == 0);
    return check_result();
}
