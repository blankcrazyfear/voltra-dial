/*
 * Host-side tests for the Voltra protocol layer.
 * Expected byte strings are frames captured from the official Beyond+ app
 * (jpamorgan/voltra-sdk, dylanmaniatakes/Beyond-Power-HomeAssistant).
 *
 *   pio test -e native
 */
#include <stdio.h>
#include <string.h>

#include <unity.h>

#include "hw/battery_filter.h"
#include "ui/mode_amount.h"
#include "ui/power_save.h"
#include "ui/set_count.h"
#include "ui/start_screen.h"
#include "ui/workout_mode.h"
#include "ui/knob_step.h"
#include "ui/units.h"
#include "voltra/isometric_test.h"
#include "voltra/voltra_protocol.h"
#include "voltra/pulled_distance.h"

using namespace voltra;

void setUp() {}
void tearDown() {}

static int nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static size_t hex2bin(const char *hex, uint8_t *out, size_t cap)
{
    size_t n = 0;
    for (; hex[0] && hex[1] && n < cap; hex += 2) {
        int hi = nibble(hex[0]);
        int lo = nibble(hex[1]);
        if (hi < 0 || lo < 0) break;
        out[n++] = (uint8_t)((hi << 4) | lo);
    }
    return n;
}

static void expect_frame(const char *expected_hex, const uint8_t *got, size_t got_len)
{
    uint8_t exp[128];
    size_t n = hex2bin(expected_hex, exp, sizeof(exp));
    TEST_ASSERT_EQUAL_UINT32(n, got_len);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, got, n);
}

void test_weight_frames_match_captures()
{
    uint8_t buf[64];
    size_t n = build_param_write_u16(buf, sizeof(buf), PARAM_BP_BASE_WEIGHT, 5, 0x0015);
    expect_frame("55130403aa1015002000110100863e0500cb3f", buf, n);
    n = build_param_write_u16(buf, sizeof(buf), PARAM_BP_BASE_WEIGHT, 100, 0x0020);
    expect_frame("55130403aa1020002000110100863e64004ddb", buf, n);
    n = build_param_write_u16(buf, sizeof(buf), PARAM_BP_BASE_WEIGHT, 200, 0x0048);
    expect_frame("55130403aa1048002000110100863ec800374e", buf, n);
}

/** The auto-load trigger is a well-formed vendor frame (cmd 0xAA, sub-command 0x12). */
void test_direct_load_trigger_frame()
{
    uint8_t buf[32];
    const uint8_t trigger[] = {VENDOR_DIRECT_LOAD};
    const size_t n = build_vendor(buf, sizeof(buf), trigger, sizeof(trigger), 0x0042);
    TEST_ASSERT_EQUAL(FRAME_OVERHEAD + 1, n);
    Packet pkt;
    TEST_ASSERT_TRUE(parse_packet(buf, n, pkt));
    TEST_ASSERT_TRUE(pkt.crc_ok);
    TEST_ASSERT_EQUAL_HEX8(0xAA, pkt.cmd);
    TEST_ASSERT_EQUAL(1, pkt.payload_len);
    TEST_ASSERT_EQUAL_HEX8(0x12, pkt.payload[0]);
}

/** Workout status pushes captured across a load, a set, rest and an unload. */
void test_workout_status_frames()
{
    static const struct { const char *hex; int status; } cases[] = {
        {"8025010002640000001e0001000000a80000000000000005", WORKOUT_STATUS_ACTIVE},
        {"8025010003640000001e0001000000a80000000000000005", WORKOUT_STATUS_RESTING},
        {"8025010004640000001e0001000000a80000000000000005", WORKOUT_STATUS_UNLOADING},
        {"80250202020000000000000d000400890500000000000001", WORKOUT_STATUS_ACTIVE},     // resistance band
        {"8025040203e803e803dc00000004008a0500000000000001", WORKOUT_STATUS_RESTING},    // isokinetic
        {"80250a02024a0100000000000004008b0500000000000001", WORKOUT_STATUS_ACTIVE},     // sled pull
        {"812b030c0001000000b20269006f029ffd1d0000", -1},   // rep telemetry, not status
    };
    for (const auto &c : cases) {
        uint8_t payload[32];
        size_t n = strlen(c.hex) / 2;
        for (size_t i = 0; i < n; i++) {
            unsigned b;
            sscanf(c.hex + 2 * i, "%2x", &b);
            payload[i] = (uint8_t)b;
        }
        Packet pkt = {};
        pkt.cmd = CMD_TELEMETRY;
        pkt.payload = payload;
        pkt.payload_len = n;
        TEST_ASSERT_EQUAL(c.status, parse_workout_status(pkt));
    }
}

/** A weight the Voltra has let go of is never put back by a load still being re-issued. */
void test_load_is_given_up_once_let_go()
{
    // a setting written during a set
    TEST_ASSERT_FALSE(load_lost(true, true, 5, WORKOUT_STATUS_ACTIVE));
    TEST_ASSERT_FALSE(load_lost(true, true, 1, WORKOUT_STATUS_RESTING));
    TEST_ASSERT_TRUE(load_lost(true, true, 5, WORKOUT_STATUS_UNLOADING));
    TEST_ASSERT_TRUE(load_lost(true, true, 1, WORKOUT_STATUS_UNLOADED));   // the mode still reads 1 (captured)
    TEST_ASSERT_TRUE(load_lost(true, true, 0, WORKOUT_STATUS_ACTIVE));
    TEST_ASSERT_TRUE(load_lost(true, true, 0, -1));
    // a tap: refused outright, or on its way, is not lost
    TEST_ASSERT_FALSE(load_lost(false, false, 0, WORKOUT_STATUS_UNLOADED));
    TEST_ASSERT_FALSE(load_lost(true, false, 0, WORKOUT_STATUS_ACTIVE));   // the push fell in the guard window (captured)
    TEST_ASSERT_TRUE(load_lost(true, false, 1, WORKOUT_STATUS_UNLOADED));
}

void test_signed_amount_turns_through_zero()
{
    TEST_ASSERT_EQUAL(-19, mode_amount::turned(-20, -19, 60));
    TEST_ASSERT_EQUAL(1, mode_amount::turned(-1, 0, 60));
    TEST_ASSERT_EQUAL(-1, mode_amount::turned(1, 0, 60));
    TEST_ASSERT_EQUAL(-60, mode_amount::turned(-60, -61, 60));
    TEST_ASSERT_EQUAL(5, mode_amount::pct_of(5, 100));
    TEST_ASSERT_EQUAL(1, mode_amount::pct_of(0, 100));
    TEST_ASSERT_EQUAL(100, mode_amount::pct_of(50, 0));
}

/** Auto load sits in mode 0x23 both while waiting and once loaded (captured). */
void test_auto_load_phases()
{
    TEST_ASSERT_TRUE(voltra_auto_loading(0x23, 11));    // waiting for the pull
    TEST_ASSERT_TRUE(voltra_auto_loading(0x23, 12));    // counting down
    TEST_ASSERT_FALSE(voltra_loaded(0x23, 12));
    TEST_ASSERT_TRUE(voltra_loaded(0x23, 13));          // countdown done
    TEST_ASSERT_TRUE(voltra_loaded(0x23, 14));          // loaded
    TEST_ASSERT_FALSE(voltra_auto_loading(0x23, 14));
    TEST_ASSERT_TRUE(voltra_auto_loading(0x23, -1));    // status not read yet
    TEST_ASSERT_TRUE(voltra_loaded(1, -1));             // plain load is unaffected
    TEST_ASSERT_FALSE(voltra_loaded(0, 14));
    TEST_ASSERT_FALSE(voltra_auto_loading(5, 11));
}

/** Resting between sets reports 1, which still has the weight on (captured). */
void test_fitness_mode_loaded_includes_idle()
{
    TEST_ASSERT_FALSE(fitness_mode_loaded(-1));   // unknown
    TEST_ASSERT_FALSE(fitness_mode_loaded(0));    // unloaded
    TEST_ASSERT_TRUE(fitness_mode_loaded(1));     // idle / resting
    TEST_ASSERT_FALSE(fitness_mode_loaded(4));    // the unload command value
    TEST_ASSERT_TRUE(fitness_mode_loaded(5));     // set active
    TEST_ASSERT_TRUE(fitness_mode_loaded(0x81));  // isometric test (captured)
    TEST_ASSERT_FALSE(fitness_mode_loaded(0x80));
}

void test_chains_frame_matches_capture()
{
    uint8_t buf[64];
    size_t n = build_param_write_u16(buf, sizeof(buf), PARAM_BP_CHAINS_WEIGHT, 0, 0x0ad3);
    expect_frame("55130403aa10d30a2000110100873e0000c6c6", buf, n);
    n = build_param_write_u16(buf, sizeof(buf), PARAM_BP_CHAINS_WEIGHT, 1, 0x0a6e);
    expect_frame("55130403aa106e0a2000110100873e0100a469", buf, n);
}

void test_load_unload_frames_match_captures()
{
    uint8_t buf[64];
    size_t n = build_param_write_u16(buf, sizeof(buf), PARAM_BP_SET_FITNESS_MODE, FITNESS_MODE_STRENGTH_LOADED, 0x0016);
    expect_frame("55130403aa1016002000110100893e05008173", buf, n);
    n = build_param_write_u16(buf, sizeof(buf), PARAM_BP_SET_FITNESS_MODE, FITNESS_MODE_STRENGTH_READY, 0x001b);
    expect_frame("55130403aa101b002000110100893e040037dd", buf, n);
    n = build_param_write_u8(buf, sizeof(buf), PARAM_FITNESS_WORKOUT_STATE, WORKOUT_STATE_ACTIVE, 0x0014);
    expect_frame("551204c7aa1014002000110100b04f01db10", buf, n);
}

void test_param_read_frame_matches_capture()
{
    uint8_t buf[64];
    const uint16_t ids[] = {PARAM_MC_DEFAULT_OFFLEN_CM, PARAM_BP_RUNTIME_POSITION_CM};
    size_t n = build_param_read(buf, sizeof(buf), ids, 2, 0x0015);
    expect_frame("55130403aa10150020000f02006a50823e8f2f", buf, n);
}

void test_app_hello_matches_capture()
{
    uint8_t buf[64];
    size_t n = build_app_hello(buf, sizeof(buf), "iPad");
    expect_frame("552904c90110000020004f69506164000000000000000000000000000000000084ab1a5f292001ea4f", buf, n);
    n = build_app_hello(buf, sizeof(buf), "iPhone");
    expect_frame("552904c90110000020004f6950686f6e6500000000000000000000000000000084ab1a5f292001" "72d8", buf, n);
}

void test_bootstrap_constants_have_valid_crcs()
{
    for (size_t i = 0; i < BOOTSTRAP_FRAME_COUNT; i++) {
        const BootFrame &f = BOOTSTRAP_FRAMES[i];
        TEST_ASSERT_EQUAL_UINT8(f.data[1], f.len);
        TEST_ASSERT_EQUAL_HEX8(f.data[3], crc8(f.data, 3));
        uint16_t crc = crc16(f.data, f.len - 2);
        TEST_ASSERT_EQUAL_HEX8(crc & 0xFF, f.data[f.len - 2]);
        TEST_ASSERT_EQUAL_HEX8(crc >> 8, f.data[f.len - 1]);
    }
}

void test_eccentric_frame_round_trips()
{
    uint8_t buf[64];
    size_t n = build_param_write_i16(buf, sizeof(buf), PARAM_BP_ECCENTRIC_WEIGHT, -25, 0x0102);
    TEST_ASSERT_EQUAL_UINT32(19, n);
    Packet p;
    TEST_ASSERT_TRUE(parse_packet(buf, n, p));
    TEST_ASSERT_TRUE(p.crc_ok);
    TEST_ASSERT_EQUAL_HEX8(CMD_PARAM_WRITE, p.cmd);
    TEST_ASSERT_EQUAL_HEX16(0x0102, p.seq);
    TEST_ASSERT_EQUAL_HEX8(0xe7, p.payload[4]);   // -25 = 0xffe7 LE
    TEST_ASSERT_EQUAL_HEX8(0xff, p.payload[5]);
}

void test_parse_async_state_push()
{
    // Device -> app push of chains = 0 (captured as "step 2" in the SDK tables)
    uint8_t buf[64];
    size_t n = hex2bin("5513040310aa13152000100100873e00009cee", buf, sizeof(buf));
    Packet p;
    TEST_ASSERT_TRUE(parse_packet(buf, n, p));
    TEST_ASSERT_TRUE(p.crc_ok);
    TEST_ASSERT_EQUAL_HEX8(CMD_ASYNC_STATE, p.cmd);
    TEST_ASSERT_EQUAL_HEX8(0x10, p.sender);
    ParamValue vals[4];
    size_t cnt = decode_params(p, vals, 4);
    TEST_ASSERT_EQUAL_UINT32(1, cnt);
    TEST_ASSERT_EQUAL_HEX16(PARAM_BP_CHAINS_WEIGHT, vals[0].id);
    TEST_ASSERT_EQUAL_INT32(0, vals[0].value);
}

void test_decode_param_read_response_with_status_byte()
{
    // Synthesise a device response: status 0x00, 3 params (weight 45, mode 5, eccentric -10)
    const uint8_t payload[] = {0x00, 0x03, 0x00, 0x86, 0x3e, 45, 0x00, 0x89, 0x3e, 0x05, 0x00, 0x88, 0x3e, 0xf6, 0xff};
    uint8_t buf[64];
    size_t n = build_frame(buf, sizeof(buf), CMD_PARAM_READ, payload, sizeof(payload), 9, 0x10, 0xAA);
    Packet p;
    TEST_ASSERT_TRUE(parse_packet(buf, n, p));
    ParamValue vals[4];
    size_t cnt = decode_params(p, vals, 4);
    TEST_ASSERT_EQUAL_UINT32(3, cnt);
    TEST_ASSERT_EQUAL_INT32(45, vals[0].value);
    TEST_ASSERT_EQUAL_INT32(5, vals[1].value);
    TEST_ASSERT_EQUAL_INT32(-10, vals[2].value);
}

static int s_frames = 0;
static size_t s_last_len = 0;
static void count_sink(void *, const uint8_t *, size_t len)
{
    s_frames++;
    s_last_len = len;
}

void test_assembler_handles_fragments_and_packing()
{
    uint8_t f1[64], f2[64];
    size_t n1 = hex2bin("5513040310aa13152000100100873e00009cee", f1, sizeof(f1));   // 19 bytes
    size_t n2 = hex2bin("551f044eaa10000020002781105eab9ef41c864ff5877a9c8c1d5f0d603e86", f2, sizeof(f2));  // 31 bytes

    FrameAssembler a;
    s_frames = 0;
    a.accept(f2, 20, count_sink, nullptr);          // first fragment
    TEST_ASSERT_EQUAL_INT(0, s_frames);
    a.accept(f2 + 20, n2 - 20, count_sink, nullptr); // rest
    TEST_ASSERT_EQUAL_INT(1, s_frames);
    TEST_ASSERT_EQUAL_UINT32(31, s_last_len);

    uint8_t packed[128];
    memcpy(packed, f1, n1);
    memcpy(packed + n1, f2, n2);
    s_frames = 0;
    a.accept(packed, n1 + n2, count_sink, nullptr);
    TEST_ASSERT_EQUAL_INT(2, s_frames);

    // Garbage before a frame is skipped
    uint8_t junk[64] = {0x01, 0x02, 0x03};
    memcpy(junk + 3, f1, n1);
    s_frames = 0;
    a.accept(junk, 3 + n1, count_sink, nullptr);
    TEST_ASSERT_EQUAL_INT(1, s_frames);
}

void test_rep_telemetry()
{
    const uint8_t payload[] = {0x81, 0x2B, 0x01, 0x02, 0x00, 0x07, 0, 0, 0, 0};
    uint8_t buf[64];
    size_t n = build_frame(buf, sizeof(buf), CMD_TELEMETRY, payload, sizeof(payload), 3, 0x10, 0xAA);
    Packet p;
    TEST_ASSERT_TRUE(parse_packet(buf, n, p));
    RepTelemetry rep;
    TEST_ASSERT_TRUE(parse_rep_telemetry(p, rep));
    TEST_ASSERT_EQUAL_UINT8(2, rep.set_count);
    TEST_ASSERT_EQUAL_UINT16(7, rep.rep_count);
    TEST_ASSERT_EQUAL_UINT8(1, rep.phase);
}

void test_activation()
{
    const uint8_t payload[] = {0x00, 0x01};
    uint8_t buf[64];
    size_t n = build_frame(buf, sizeof(buf), CMD_ACTIVATION, payload, sizeof(payload), 3, 0x10, 0xAA);
    Packet p;
    TEST_ASSERT_TRUE(parse_packet(buf, n, p));
    TEST_ASSERT_EQUAL_INT(1, parse_activation(p));
}

// ---------------------------------------------------------------------------
// Knob stepping
// ---------------------------------------------------------------------------

void test_fine_steps_are_one_pound()
{
    using namespace knobstep;
    TEST_ASSERT_EQUAL_INT(46, apply_step(45, 1, STEP_FINE_LB));
    TEST_ASSERT_EQUAL_INT(44, apply_step(45, -1, STEP_FINE_LB));
    TEST_ASSERT_EQUAL_INT(48, apply_step(45, 3, STEP_FINE_LB));
    // Fine mode must be able to reach values that are not multiples of 5.
    TEST_ASSERT_EQUAL_INT(47, apply_step(46, 1, STEP_FINE_LB));
}

void test_coarse_steps_snap_to_multiples_of_five()
{
    using namespace knobstep;
    // Already on a multiple: plain 5 lb moves.
    TEST_ASSERT_EQUAL_INT(50, apply_step(45, 1, STEP_COARSE_LB));
    TEST_ASSERT_EQUAL_INT(40, apply_step(45, -1, STEP_COARSE_LB));
    TEST_ASSERT_EQUAL_INT(60, apply_step(45, 3, STEP_COARSE_LB));
    // Off a multiple: the first coarse detent snaps in the direction of travel
    // rather than overshooting to 52 / 42.
    TEST_ASSERT_EQUAL_INT(50, apply_step(47, 1, STEP_COARSE_LB));
    TEST_ASSERT_EQUAL_INT(45, apply_step(47, -1, STEP_COARSE_LB));
    TEST_ASSERT_EQUAL_INT(55, apply_step(47, 2, STEP_COARSE_LB));
}

void test_coarse_steps_snap_correctly_below_zero()
{
    using namespace knobstep;
    // Eccentric goes negative, so the snapping must round the right way there too.
    TEST_ASSERT_EQUAL_INT(-5, apply_step(-7, 1, STEP_COARSE_LB));
    TEST_ASSERT_EQUAL_INT(-10, apply_step(-7, -1, STEP_COARSE_LB));
    TEST_ASSERT_EQUAL_INT(-5, apply_step(-10, 1, STEP_COARSE_LB));
    TEST_ASSERT_EQUAL_INT(-15, apply_step(-10, -1, STEP_COARSE_LB));
    TEST_ASSERT_EQUAL_INT(0, apply_step(-3, 1, STEP_COARSE_LB));
    TEST_ASSERT_EQUAL_INT(5, apply_step(0, 1, STEP_COARSE_LB));
    TEST_ASSERT_EQUAL_INT(-5, apply_step(0, -1, STEP_COARSE_LB));
}

void test_slow_turn_stays_fine()
{
    knobstep::RateTracker r;
    uint32_t t = 1000;
    // One detent every 250 ms: comfortably slower than the coarse threshold.
    for (int i = 0; i < 6; i++) {
        TEST_ASSERT_EQUAL_INT(knobstep::STEP_FINE_LB, r.step(1, t));
        t += 250;
    }
    TEST_ASSERT_FALSE(r.coarse());
}

void test_fast_turn_becomes_coarse()
{
    knobstep::RateTracker r;
    uint32_t t = 1000;
    // First detent after idle is always fine.
    TEST_ASSERT_EQUAL_INT(knobstep::STEP_FINE_LB, r.step(1, t));
    // Then a fast spin: a detent every 25 ms.
    t += 25;
    TEST_ASSERT_EQUAL_INT(knobstep::STEP_COARSE_LB, r.step(1, t));
    for (int i = 0; i < 5; i++) {
        t += 25;
        TEST_ASSERT_EQUAL_INT(knobstep::STEP_COARSE_LB, r.step(1, t));
    }
    TEST_ASSERT_TRUE(r.coarse());
}

void test_several_detents_in_one_poll_are_coarse()
{
    knobstep::RateTracker r;
    uint32_t t = 1000;
    r.step(1, t);
    // The UI polls every 25 ms; 4 detents in one poll is a fast spin.
    t += 25;
    TEST_ASSERT_EQUAL_INT(knobstep::STEP_COARSE_LB, r.step(4, t));
}

/** Live resistance in rep telemetry (captured at 20 lb base). */
void test_live_force_from_rep_telemetry()
{
    static const struct { const char *hex; int tenths; uint8_t phase; } cases[] = {
        // 50% chains, top of the pull: the Voltra showed 30
        {"812b01030002000000e4022c01c002ffff00000000000000000000dcef2100b603000000000000000000002701", 300, 1},
        // +20% eccentric, lowering: the Voltra showed 24
        {"812b030400020000002003f3001003a8fe26000000000000000000574722007e040000960000005f000000f000", 243, 3},
    };
    for (const auto &c : cases) {
        uint8_t payload[64];
        const size_t n = strlen(c.hex) / 2;
        for (size_t i = 0; i < n; i++) {
            unsigned b;
            sscanf(c.hex + 2 * i, "%2x", &b);
            payload[i] = (uint8_t)b;
        }
        Packet pkt = {};
        pkt.cmd = CMD_TELEMETRY;
        pkt.payload = payload;
        pkt.payload_len = n;
        RepTelemetry rep;
        TEST_ASSERT_TRUE(parse_rep_telemetry(pkt, rep));
        TEST_ASSERT_EQUAL(c.tenths, rep.force_tenths_lb);
        TEST_ASSERT_EQUAL(c.phase, rep.phase);
        TEST_ASSERT_EQUAL(2, rep.rep_count);
    }
}

/** "Pulled out" is measured from the cable length setting (captured at 0, 50 and 38 cm). */
void test_cable_pulled_out_from_set_length()
{
    TEST_ASSERT_FALSE(cable_pulled_out(0, 0));      // length 0, resting
    TEST_ASSERT_TRUE(cable_pulled_out(44, 0));      // length 0, pulled out
    TEST_ASSERT_FALSE(cable_pulled_out(50, 50));    // 20 in setting, resting
    TEST_ASSERT_FALSE(cable_pulled_out(38, 37));    // 15 in setting, resting
    TEST_ASSERT_TRUE(cable_pulled_out(88, 37));     // 15 in setting, pulled out
    TEST_ASSERT_FALSE(cable_pulled_out(5, -1));     // setting not read yet: from 0
    TEST_ASSERT_TRUE(cable_pulled_out(30, -1));
}

/** The Voltra's max-weight setting (captured at 180, 220 and 250 lb) caps the weight. */
void test_max_weight_setting()
{
    TEST_ASSERT_EQUAL(180, max_weight_from_setting(180));
    TEST_ASSERT_EQUAL(220, max_weight_from_setting(220));
    TEST_ASSERT_EQUAL(250, max_weight_from_setting(250));
    TEST_ASSERT_EQUAL(-1, max_weight_from_setting(0));     // not answered / garbage
    TEST_ASSERT_EQUAL(-1, max_weight_from_setting(400));
}

void test_pause_returns_to_fine()
{
    knobstep::RateTracker r;
    uint32_t t = 1000;
    r.step(1, t);
    t += 25;
    TEST_ASSERT_EQUAL_INT(knobstep::STEP_COARSE_LB, r.step(1, t));
    // Let go of the knob, then nudge it again: back to 1 lb.
    t += knobstep::IDLE_RESET_MS + 10;
    TEST_ASSERT_EQUAL_INT(knobstep::STEP_FINE_LB, r.step(1, t));
    TEST_ASSERT_FALSE(r.coarse());
}

void test_hysteresis_holds_mode_in_the_dead_band()
{
    knobstep::RateTracker r;
    uint32_t t = 1000;
    r.step(1, t);
    t += 30;
    TEST_ASSERT_EQUAL_INT(knobstep::STEP_COARSE_LB, r.step(1, t));   // now coarse
    // 100 ms sits between the exit and enter thresholds: stay coarse.
    t += 100;
    TEST_ASSERT_EQUAL_INT(knobstep::STEP_COARSE_LB, r.step(1, t));
    // Slower than the exit threshold: drop back to fine.
    t += 200;
    TEST_ASSERT_EQUAL_INT(knobstep::STEP_FINE_LB, r.step(1, t));
    // And 100 ms while fine keeps it fine.
    t += 100;
    TEST_ASSERT_EQUAL_INT(knobstep::STEP_FINE_LB, r.step(1, t));
}

void test_direction_reversal_keeps_stepping_sane()
{
    using namespace knobstep;
    // Spin up to 100, reverse: should come back down on multiples of 5.
    int v = 100;
    v = apply_step(v, -1, STEP_COARSE_LB);
    TEST_ASSERT_EQUAL_INT(95, v);
    v = apply_step(v, 1, STEP_COARSE_LB);
    TEST_ASSERT_EQUAL_INT(100, v);
    // Then fine-tune down to an exact odd value.
    v = apply_step(v, -1, STEP_FINE_LB);
    TEST_ASSERT_EQUAL_INT(99, v);
}

// ---------------------------------------------------------------------------
// Display units (ui/units.h)
// ---------------------------------------------------------------------------
void test_kg_matches_what_the_voltra_stores()
{
    // Captured on a Voltra in kg mode: what it showed, and the pounds it stored.
    const int shown_x10[] = {200, 205, 210, 225};
    const int stored_lb[] = {44, 45, 46, 50};
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_INT(stored_lb[i], units::to_lb(shown_x10[i], true));
        TEST_ASSERT_EQUAL_INT(shown_x10[i], units::from_lb(stored_lb[i], true));
    }
}

void test_every_half_kg_survives_the_round_trip_through_pounds()
{
    for (int x10 = -1200; x10 <= 1200; x10 += 5)
        TEST_ASSERT_EQUAL_INT(x10, units::from_lb(units::to_lb(x10, true), true));
}

void test_kg_steps_are_two_and_a_half_and_five_kilograms()
{
    // fine from 20.0 kg (44 lb): 22.5 kg = 50 lb, then 25.0; down to 17.5
    TEST_ASSERT_EQUAL_INT(50, units::step_lb(44, 1, false, true));
    TEST_ASSERT_EQUAL_INT(250, units::from_lb(units::step_lb(44, 2, false, true), true));
    TEST_ASSERT_EQUAL_INT(175, units::from_lb(units::step_lb(44, -1, false, true), true));
    // fine from 20.5 kg (set on the Voltra) snaps to 22.5 up, 20.0 down
    TEST_ASSERT_EQUAL_INT(225, units::from_lb(units::step_lb(45, 1, false, true), true));
    TEST_ASSERT_EQUAL_INT(200, units::from_lb(units::step_lb(45, -1, false, true), true));
    // coarse from 20.5 kg snaps to 25.0, then 30.0; down to 20.0
    TEST_ASSERT_EQUAL_INT(250, units::from_lb(units::step_lb(45, 1, true, true), true));
    TEST_ASSERT_EQUAL_INT(300, units::from_lb(units::step_lb(45, 2, true, true), true));
    TEST_ASSERT_EQUAL_INT(200, units::from_lb(units::step_lb(45, -1, true, true), true));
    // every single detent changes the pound value, in both directions
    for (int lb = 5; lb < 250; lb++) {
        TEST_ASSERT_TRUE(units::step_lb(lb, 1, false, true) > lb);
        TEST_ASSERT_TRUE(units::step_lb(lb, -1, false, true) < lb);
    }
}

void test_lb_mode_steps()
{
    for (int lb = -50; lb <= 250; lb++) {
        TEST_ASSERT_EQUAL_INT(knobstep::apply_step(lb, 1, 5), units::step_lb(lb, 1, false, false));
        TEST_ASSERT_EQUAL_INT(knobstep::apply_step(lb, -1, 5), units::step_lb(lb, -1, false, false));
        TEST_ASSERT_EQUAL_INT(knobstep::apply_step(lb, 1, 10), units::step_lb(lb, 1, true, false));
        TEST_ASSERT_EQUAL_INT(knobstep::apply_step(lb, -2, 10), units::step_lb(lb, -2, true, false));
    }
    TEST_ASSERT_EQUAL_INT(450, units::from_lb(45, false));
    TEST_ASSERT_EQUAL_INT(200, units::from_lb_tenths(204, false));   // live 20.4 lb shows 20
}

void test_value_text()
{
    char w[12], f[4], buf[16];
    units::split(225, false, true, w, sizeof(w), f, sizeof(f));
    TEST_ASSERT_EQUAL_STRING("22", w);
    TEST_ASSERT_EQUAL_STRING(".5", f);
    units::split(200, false, true, w, sizeof(w), f, sizeof(f));   // kg: ".0" stays
    TEST_ASSERT_EQUAL_STRING("20", w);
    TEST_ASSERT_EQUAL_STRING(".0", f);
    units::split(450, false, false, w, sizeof(w), f, sizeof(f));  // lb: no decimal
    TEST_ASSERT_EQUAL_STRING("45", w);
    TEST_ASSERT_EQUAL_STRING("", f);
    units::format(buf, sizeof(buf), 25, true, true);
    TEST_ASSERT_EQUAL_STRING("+2.5", buf);
    units::format(buf, sizeof(buf), -5, true, true);
    TEST_ASSERT_EQUAL_STRING("-0.5", buf);
    units::format(buf, sizeof(buf), 0, true, true);
    TEST_ASSERT_EQUAL_STRING("+0.0", buf);
    units::format(buf, sizeof(buf), 0, true, false);
    TEST_ASSERT_EQUAL_STRING("+0", buf);
    TEST_ASSERT_EQUAL_INT(95, units::from_lb_tenths(204, true));   // 20.4 lb = 9.25 kg -> 9.5
}

void test_kg_minimum_is_two_kilograms_as_on_the_voltra()
{
    // Captured, set on the Voltra in kg: 3.0 kg -> 7 lb, 2.5 -> 6, lowest (2.0) -> 5.
    TEST_ASSERT_EQUAL_INT(30, units::weight_from_lb(7, true));
    TEST_ASSERT_EQUAL_INT(25, units::weight_from_lb(6, true));
    TEST_ASSERT_EQUAL_INT(20, units::weight_from_lb(5, true));
    TEST_ASSERT_EQUAL_INT(50, units::weight_from_lb(5, false));   // lb mode untouched
    // knob: 2.5 kg down is 2.0 kg (sent as 4 lb, clamped by set_weight to 5); 2.0 up is 2.5
    TEST_ASSERT_TRUE(units::step_weight_lb(6, -1, false, true) <= 5);
    TEST_ASSERT_EQUAL_INT(6, units::step_weight_lb(5, 1, false, true));
    TEST_ASSERT_TRUE(units::step_weight_lb(5, -1, false, true) <= 5);   // stays at the minimum
    // every other weight shows as before
    for (int lb = 6; lb <= 250; lb++)
        TEST_ASSERT_EQUAL_INT(units::from_lb(lb, true), units::weight_from_lb(lb, true));
}

// ---------------------------------------------------------------------------
// Knob battery
// ---------------------------------------------------------------------------
static void test_battery_is_steady_with_noisy_readings()
{
    // As measured on the knob: up to +-85 mV around a constant voltage, mostly closer in
    // (standard deviation 27 mV there, 35 mV here).
    for (int base = 3450; base <= 4150; base += 50) {
        battery::Filter f;
        uint32_t seed = 1;
        int prev = battery::UNKNOWN, lo = 100, hi = 0, rises = 0;
        for (int i = 0; i < 600; i++) {
            int noise = 0;
            for (int k = 0; k < 2; k++) {
                seed = seed * 1103515245u + 12345u;
                noise += (int)((seed >> 16) % 171) - 85;
            }
            const int pct = f.update(base + noise / 2);
            if (i < 9) continue;   // settling
            if (i == 9) prev = pct;
            if (pct > prev) rises++;
            prev = pct;
            if (pct < lo) lo = pct;
            if (pct > hi) hi = pct;
        }
        TEST_ASSERT_EQUAL_INT(0, rises);
        TEST_ASSERT_LESS_OR_EQUAL_INT(8, hi - lo);   // unfiltered: ~30
        TEST_ASSERT_INT_WITHIN(6, battery::percent_from_mv(base), prev);
    }
}

static void test_battery_follows_discharge()
{
    battery::Filter f;
    int pct = 0;
    for (int mv = 4200; mv >= 3500; mv--) {
        for (int i = 0; i < 10; i++) pct = f.update(mv);
    }
    TEST_ASSERT_INT_WITHIN(1, 5, pct);
}

static void test_battery_usb_power_and_unplugging()
{
    battery::Filter f;
    TEST_ASSERT_EQUAL_INT(battery::ON_USB, f.update(4810));   // as measured on USB
    TEST_ASSERT_EQUAL_INT(battery::ON_USB, f.update(0));
    // unplugged: starts afresh from the battery, not from the USB voltage
    int pct = 0;
    for (int i = 0; i < 10; i++) pct = f.update(3800);
    TEST_ASSERT_EQUAL_INT(45, pct);
    TEST_ASSERT_EQUAL_INT(battery::ON_USB, f.update(4810));
    // charged meanwhile: the higher charge shows at once
    for (int i = 0; i < 10; i++) pct = f.update(4100);
    TEST_ASSERT_EQUAL_INT(94, pct);
    TEST_ASSERT_EQUAL_INT(100, battery::percent_from_mv(4140));   // full, just off the charger
    TEST_ASSERT_EQUAL_INT(78, battery::percent_from_mv(4000));
}

static void test_pulled_distance()
{
    // captured in sled pull, the outward cable moves adding up to 1850 mm
    const char *hex = "8440010003008600c8011600000065008f00070000003a070000680600009e030000c1020000";
    uint8_t payload[40];
    const size_t n = strlen(hex) / 2;
    for (size_t i = 0; i < n; i++) {
        unsigned b;
        sscanf(hex + 2 * i, "%2x", &b);
        payload[i] = (uint8_t)b;
    }
    Packet pkt = {};
    pkt.cmd = CMD_TELEMETRY;
    pkt.payload = payload;
    pkt.payload_len = n;
    TEST_ASSERT_EQUAL_INT(1850, parse_pulled_mm(pkt));
    pkt.payload_len = 25;
    TEST_ASSERT_EQUAL_INT(-1, parse_pulled_mm(pkt));

    char w[12], f[4];
    workout_mode::split(workout_mode::SLED, 154, true, w, sizeof(w), f, sizeof(f));
    TEST_ASSERT_EQUAL_STRING("70", w);   // captured: its weight, 70 kg
    TEST_ASSERT_EQUAL_STRING(".0", f);
    TEST_ASSERT_EQUAL_STRING("kg", workout_mode::unit(workout_mode::SLED, true));
}

static void test_distance_between_totals()
{
    // captured sled pull: {0, cable position} and {1, the Voltra's own total}, in mm
    static const int rows[][2] = {
        {0, 5}, {0, 6}, {0, 7}, {0, 9}, {0, 10}, {0, 11}, {0, 13}, {0, 14}, {0, 15}, {0, 32},
        {0, 71}, {0, 95}, {0, 115}, {0, 141}, {0, 172}, {0, 202}, {0, 231}, {0, 258}, {0,
        287}, {0, 321}, {0, 359}, {0, 399}, {0, 440}, {0, 484}, {0, 535}, {0, 592}, {0, 637},
        {0, 654}, {0, 651}, {0, 621}, {0, 577}, {0, 555}, {0, 542}, {0, 510}, {0, 466}, {0,
        437}, {0, 423}, {0, 406}, {0, 383}, {0, 365}, {0, 350}, {0, 333}, {0, 320}, {0, 313},
        {0, 302}, {0, 283}, {0, 270}, {0, 265}, {0, 255}, {0, 231}, {0, 209}, {0, 204}, {0,
        214}, {0, 238}, {0, 303}, {0, 370}, {0, 431}, {0, 494}, {1, 650}, {0, 558}, {0, 628},
        {0, 693}, {0, 758}, {0, 803}, {0, 812}, {0, 807}, {0, 783}, {0, 763}, {0, 758}, {1,
        1260}, {0, 746}, {0, 722}, {0, 705}, {0, 700}, {0, 705}, {0, 730}, {0, 804}, {0, 895},
        {0, 974}, {1, 1260}, {0, 1033}, {0, 1066}, {0, 1081}, {0, 1077}, {0, 1058}, {0, 1039},
        {0, 1014}, {0, 991}, {0, 969}, {1, 1640}, {0, 949}, {0, 937}, {0, 933}, {0, 934},
        {0, 956}, {0, 1025}, {0, 1100}, {0, 1133}, {0, 1144}, {0, 1145}, {1, 1640}, {0, 1143},
        {0, 1127}, {0, 1100}, {0, 1061}, {0, 1020}, {0, 977}, {0, 922}, {0, 867}, {0, 822},
        {0, 782}, {1, 1850}, {0, 742}, {0, 699}, {0, 652}, {0, 604}, {0, 561}, {0, 520}, {0,
        477}, {0, 431}, {0, 386}, {0, 345}, {1, 1850}, {0, 310}, {0, 275}, {0, 233}, {0, 184},
        {0, 144}, {0, 112}, {0, 77}, {0, 40}, {0, 13}, {0, 11}, {1, 1850}, {0, 10}, {0, 9},
        {0, 8}, {0, 7}, {0, 6}, {1, 1850}, {0, 6}, {1, 1850}, {0, 6}, {1, 1850}, {0, 6}, {1,
        1850}, {0, 6}};
    PulledDistance d;
    int before = 0;
    for (const auto &r : rows) {
        if (r[0]) d.total(r[1]);
        else d.position(r[1]);
        TEST_ASSERT_GREATER_OR_EQUAL_INT(before, d.mm());                  // never drops
        if (r[0]) TEST_ASSERT_INT_WITHIN(700, r[1], d.mm());               // ahead by under a second
        before = d.mm();
    }
    TEST_ASSERT_INT_WITHIN(10, 1850, d.mm());                              // the resting cable jitters
    const int first = d.mm();
    d.total(620);                                                          // next set after a rest
    TEST_ASSERT_EQUAL_INT(1850 + 620, d.mm());
    d.total(900);
    TEST_ASSERT_EQUAL_INT(1850 + 900, d.mm());
    TEST_ASSERT_GREATER_THAN_INT(first, d.mm());
    d.reset();
    d.position(500);
    TEST_ASSERT_EQUAL_INT(0, d.mm());
}

static void test_sled_goal()
{
    // captured: no goal, 12.5 m, 25 m; and a resistance band frame, which has none
    static const struct { const char *hex; int mm; } cases[] = {
        {"80250a0202dc000000000000000400", 0},
        {"80250a0202dc00000000007d000400", 12500},
        {"80250a0202dc0000000000fa000400", 25000},
        {"80250202020000000000000d000400", -1},
    };
    for (const auto &c : cases) {
        uint8_t payload[32];
        const size_t n = strlen(c.hex) / 2;
        for (size_t i = 0; i < n; i++) {
            unsigned b;
            sscanf(c.hex + 2 * i, "%2x", &b);
            payload[i] = (uint8_t)b;
        }
        Packet pkt = {};
        pkt.cmd = CMD_TELEMETRY;
        pkt.payload = payload;
        pkt.payload_len = n;
        TEST_ASSERT_EQUAL_INT(c.mm, parse_sled_goal_mm(pkt));
    }
}

static void test_other_workout_modes()
{
    namespace wm = workout_mode;
    char w[12], f[4];
    TEST_ASSERT_TRUE(wm::is_weight(-1) && wm::is_weight(0) && wm::is_weight(1) && !wm::is_weight(wm::BAND));
    TEST_ASSERT_TRUE(wm::has_value(wm::BAND) && wm::has_value(wm::DAMPER) && wm::has_value(wm::ROWING) && !wm::has_value(wm::CUSTOM_CURVE) && !wm::has_value(wm::SLED));
    TEST_ASSERT_TRUE(wm::is_started(wm::SLED) && wm::is_started(wm::ROWING) && !wm::is_started(wm::WEIGHT));
    TEST_ASSERT_EQUAL_HEX16(0x5362, voltra::mode_value_param(wm::BAND));
    TEST_ASSERT_EQUAL_HEX16(0x5513, voltra::mode_value_param(wm::SLED));
    // captured: 10 kg custom, then presets 3 and 4 with that custom weight kept
    TEST_ASSERT_EQUAL(22, voltra::sled_custom_lb(0x00000016));
    TEST_ASSERT_EQUAL(0, voltra::sled_preset(0x00000016));
    TEST_ASSERT_EQUAL(22, voltra::sled_custom_lb(0x03000016));
    TEST_ASSERT_EQUAL(3, voltra::sled_preset(0x03000016));
    TEST_ASSERT_EQUAL(22, wm::sled_weight(22, 0));
    // in the order they were tapped: Women, Women Pro, Men, Men Pro, doubles, relay
    const struct { int preset, kg; const char *name; } sleds[] = {
        {3, 78, "Women"}, {4, 103, "Women Pro"}, {1, 103, "Men"}, {2, 153, "Men Pro"},
        {6, 78, "Doubles Women"}, {5, 103, "Doubles Men"}, {7, 103, "Doubles Mixed"},
        {9, 78, "Relay Women"}, {8, 103, "Relay Men"}, {10, 103, "Relay Mixed"}};
    for (const auto &p : sleds) {
        TEST_ASSERT_EQUAL(p.kg * 10, units::from_lb(wm::sled_weight(22, p.preset), true));
        TEST_ASSERT_EQUAL_STRING(p.name, wm::SLED_PRESETS[p.preset - 1].name);
    }
    // Distances, as listed on the Voltra; the sled's custom one is the register's value, 1000 for 100 m.
    TEST_ASSERT_EQUAL(1000, sled_custom_distance(0x000003e8));
    TEST_ASSERT_EQUAL(6, wm::distance_count(wm::ROWING, 1000));
    TEST_ASSERT_EQUAL(4, wm::distance_count(wm::SLED, 1000));
    TEST_ASSERT_EQUAL(3, wm::distance_count(wm::SLED, 0));
    TEST_ASSERT_EQUAL(0, wm::distance_count(wm::BAND, 1000));
    TEST_ASSERT_EQUAL(50000, wm::distance(wm::ROWING, 5, 1000));
    TEST_ASSERT_EQUAL(125, wm::distance(wm::SLED, 0, 1000));
    TEST_ASSERT_EQUAL(1000, wm::distance(wm::SLED, 3, 1000));
    TEST_ASSERT_EQUAL_HEX32(0x01003E06, cardio_distance_switch(0));   // 50 m, from the Android port
    TEST_ASSERT_EQUAL_HEX32(0x01003E0B, cardio_distance_switch(5));
    TEST_ASSERT_EQUAL_HEX32(0x020003e8, sled_distance_value(0, 1000));   // 12.5 m
    TEST_ASSERT_EQUAL_HEX32(0x030003e8, sled_distance_value(1, 1000));   // 25 m
    TEST_ASSERT_EQUAL_HEX32(0x040003e8, sled_distance_value(2, 1000));   // 50 m
    TEST_ASSERT_EQUAL_HEX32(0x010003e8, sled_distance_value(3, 1000));   // custom
    TEST_ASSERT_EQUAL_HEX32(0x000003e8, sled_distance_value(-1, 1000));  // Just Pull
    TEST_ASSERT_EQUAL(1000, sled_custom_distance(0x030003e8));
    TEST_ASSERT_EQUAL(-1, wm::sled_weight(22, 11));
    TEST_ASSERT_EQUAL(-1, wm::sled_weight(22, 200));
    TEST_ASSERT_EQUAL_HEX16(0, voltra::mode_value_param(wm::WEIGHT));
    // captured pairs: the Voltra's kg and the pounds it stored
    TEST_ASSERT_EQUAL_INT(11, wm::step(wm::BAND, 13, -3, true, 229, true));     // lowest
    TEST_ASSERT_EQUAL_INT(28, wm::step(wm::BAND, 11, 3, false, 229, true));     // 5 -> 12.5 kg
    TEST_ASSERT_EQUAL_INT(13, wm::nudge(wm::BAND, 11, 1, 229, true) + 1);       // 5.5 kg = 12 lb
    TEST_ASSERT_EQUAL_INT(229, wm::step(wm::BAND, 225, 5, true, 229, true));
    wm::split(wm::BAND, 28, true, w, sizeof(w), f, sizeof(f));
    TEST_ASSERT_EQUAL_STRING("12", w);
    TEST_ASSERT_EQUAL_STRING(".5", f);
    // speed
    TEST_ASSERT_EQUAL_INT(550, wm::step(wm::ISOKINETIC, 500, 1, false, 229, true));
    TEST_ASSERT_EQUAL_INT(600, wm::step(wm::ISOKINETIC, 550, 1, true, 229, true));
    TEST_ASSERT_EQUAL_INT(100, wm::nudge(wm::ISOKINETIC, 100, -1, 229, true));
    TEST_ASSERT_EQUAL_INT(2000, wm::step(wm::ISOKINETIC, 1950, 4, true, 229, true));
    wm::split(wm::ISOKINETIC, 1050, true, w, sizeof(w), f, sizeof(f));
    TEST_ASSERT_EQUAL_STRING("1", w);
    TEST_ASSERT_EQUAL_STRING(".05", f);
}

static void test_resistance_band()
{
    namespace wm = workout_mode;
    // Captured in a band: at rest, and near the top of a pull (13 lb = 6 kg set).
    const struct { const char *hex; int target; } cases[] = {
        {"812b00010000000000000000000400000000000000000000000000a7b76f000000000000000000000000003200", 50},
        {"812b0101000100460016037c00e002bc0118000000000000000000dfe86f00bf04000000000000000000007e00", 126},
        {"812b000100000000000000000004", -1},
    };
    for (const auto &c : cases) {
        uint8_t payload[64];
        const size_t n = strlen(c.hex) / 2;
        for (size_t i = 0; i < n; i++) {
            unsigned b;
            sscanf(c.hex + 2 * i, "%2x", &b);
            payload[i] = (uint8_t)b;
        }
        Packet pkt = {};
        pkt.cmd = CMD_TELEMETRY;
        pkt.payload = payload;
        pkt.payload_len = n;
        RepTelemetry rep;
        TEST_ASSERT_TRUE(parse_rep_telemetry(pkt, rep));
        TEST_ASSERT_EQUAL(c.target, rep.target_tenths_lb);
    }
    TEST_ASSERT_EQUAL(20, wm::live_x10(50, true));     // as the app shows a 5 kg band at rest
    TEST_ASSERT_EQUAL(50, wm::live_x10(110, true));    // and fully stretched
    TEST_ASSERT_EQUAL(50, wm::live_x10(50, false));
    TEST_ASSERT_EQUAL(105, wm::step_length(100, 1, false));
    TEST_ASSERT_EQUAL(110, wm::step_length(105, 1, true));
    TEST_ASSERT_EQUAL(120, wm::step_length(110, 1, true));
    TEST_ASSERT_EQUAL(wm::LEN_MIN_CM, wm::step_length(60, -4, false));
    TEST_ASSERT_EQUAL(wm::LEN_MAX_CM, wm::step_length(250, 3, true));
}

static void test_damper()
{
    namespace wm = workout_mode;
    TEST_ASSERT_EQUAL(0, wm::step(wm::DAMPER, 0, -1, false, 230, true));
    TEST_ASSERT_EQUAL(1, wm::step(wm::DAMPER, 0, 1, true, 230, true));   // spun too: one level
    TEST_ASSERT_EQUAL(9, wm::step(wm::DAMPER, 8, 3, false, 230, true));
    TEST_ASSERT_EQUAL(5, wm::nudge(wm::DAMPER, 6, -1, 230, true));
    char w[12], f[4];
    wm::split(wm::DAMPER, 6, true, w, sizeof(w), f, sizeof(f));
    TEST_ASSERT_EQUAL_STRING("27", w);
    TEST_ASSERT_EQUAL_STRING("", f);
    TEST_ASSERT_EQUAL_STRING("VII", wm::damper_numeral(6));
    TEST_ASSERT_EQUAL(PARAM_DAMPER_LEVEL, mode_value_param(wm::DAMPER));

    // Captured in isokinetic: 16.3 lb x 0.665 m/s = 48 W on the way back
    const uint8_t rep_frame[] = {0x81, 0x2b, 0x03, 0x01, 0x00, 0x01, 0, 0, 0, 0xc6, 0x02, 0xa3, 0x00,
                                 0xdb, 0x01, 0x67, 0xfd, 0x30, 0x00, 0, 0, 0};
    Packet pkt = {};
    pkt.cmd = CMD_TELEMETRY;
    pkt.payload = rep_frame;
    pkt.payload_len = sizeof(rep_frame);
    RepTelemetry rep;
    TEST_ASSERT_TRUE(parse_rep_telemetry(pkt, rep));
    TEST_ASSERT_EQUAL(48, rep.power_w);
    TEST_ASSERT_EQUAL(-1, parse_pull_peak_w(pkt));
    // and its summary of a pull: 14 W at most
    uint8_t sum[] = {0x82, 0x3b, 0x01, 0x49, 0x01, 0, 0, 0, 0xe8, 0x03, 0, 0, 0, 0, 0, 0, 0xc6, 0x02,
                     0x7b, 0x02, 0x27, 0x02, 0x4f, 0x02, 0x0e, 0, 0, 0, 0x06, 0, 0, 0};
    pkt.payload = sum;
    pkt.payload_len = sizeof(sum);
    TEST_ASSERT_EQUAL(14, parse_pull_peak_w(pkt));
    sum[2] = 0x02;   // the way back
    TEST_ASSERT_EQUAL(-1, parse_pull_peak_w(pkt));
}

static void test_cardio()
{
    namespace wm = workout_mode;
    // captured rowing, 100 s in: 23 strokes a minute, 4:15 now, 4:22 on average, 179 m
    uint8_t row[] = {0x95, 0x25, 0x17, 0xfa, 0x09, 0, 0, 0x3c, 0x0a, 0, 0, 0x6a, 0x85, 0x01, 0, 0, 0, 0, 0, 0x1c,
                     0x10, 0, 0, 0xb8, 0x0b, 0, 0, 0x5d, 0x16, 0, 0, 0, 0, 0, 0, 0xb3, 0, 0, 0};
    Packet pkt;
    pkt.cmd = CMD_TELEMETRY;
    pkt.payload = row;
    pkt.payload_len = sizeof(row);
    CardioTelemetry c;
    TEST_ASSERT_TRUE(parse_cardio(pkt, c));
    TEST_ASSERT_EQUAL(23, c.strokes_min);
    TEST_ASSERT_EQUAL(2554, c.pace_tenths);
    TEST_ASSERT_EQUAL(2620, c.avg_pace_tenths);
    TEST_ASSERT_EQUAL(99690, c.ms);
    TEST_ASSERT_EQUAL(179, c.distance_m);
    TEST_ASSERT_EQUAL(0, c.goal_m);
    TEST_ASSERT_EQUAL(179, c.shown_m());
    row[31] = 200;   // captured: 50 and 100 there in Distance; it counts down, as on the Voltra
    TEST_ASSERT_TRUE(parse_cardio(pkt, c));
    TEST_ASSERT_EQUAL(21, c.shown_m());
    row[31] = 150;
    TEST_ASSERT_TRUE(parse_cardio(pkt, c));
    TEST_ASSERT_EQUAL(0, c.shown_m());
    TEST_ASSERT_EQUAL(-1, parse_cardio_ski(pkt));
    pkt.payload_len = 38;
    TEST_ASSERT_FALSE(parse_cardio(pkt, c));
    // captured workout status of each: kind 8 and 9
    uint8_t status[39] = {0x80, 0x25, 0x08, 0x02, 0x01};
    pkt.payload = status;
    pkt.payload_len = sizeof(status);
    TEST_ASSERT_EQUAL(0, parse_cardio_ski(pkt));
    status[2] = 9;
    TEST_ASSERT_EQUAL(1, parse_cardio_ski(pkt));
    status[2] = 5;
    TEST_ASSERT_EQUAL(-1, parse_cardio_ski(pkt));

    TEST_ASSERT_TRUE(fitness_mode_loaded(0x11));   // captured from start to finish
    TEST_ASSERT_TRUE(fitness_mode_loaded(0x15));
    TEST_ASSERT_FALSE(fitness_mode_loaded(0x10));
    TEST_ASSERT_FALSE(fitness_mode_loaded(0x14));
    TEST_ASSERT_FALSE(fitness_mode_loaded(0x23));

    char w[12], f[4];
    wm::split(wm::ROWING, 2, true, w, sizeof(w), f, sizeof(f));
    TEST_ASSERT_EQUAL_STRING("3", w);
    TEST_ASSERT_EQUAL_STRING("", wm::unit(wm::ROWING, true));
    TEST_ASSERT_EQUAL(9, wm::step(wm::ROWING, 8, 3, false, 230, true));
    TEST_ASSERT_EQUAL(0, wm::nudge(wm::ROWING, 0, -1, 230, true));
    // its settings are open on the Voltra: the workout state reads 0, the screen id 0x30 (captured)
    TEST_ASSERT_EQUAL(3, open_mode(3, 0x3D, 0, false));
    TEST_ASSERT_EQUAL(3, open_mode(0, 0x30, 3, false));
    TEST_ASSERT_EQUAL(3, open_mode(0, -1, 3, true));
    TEST_ASSERT_EQUAL(3, open_mode(0, SCREEN_CARDIO, 3, true));
    TEST_ASSERT_EQUAL(0, open_mode(0, SCREEN_CARDIO, 3, false));
    TEST_ASSERT_EQUAL(0, open_mode(0, 0, 3, true));   // the menu
    TEST_ASSERT_EQUAL(3, open_mode(0, 0x30, 0, false));   // connected with it open
    wm::clock(w, sizeof(w), 264);
    TEST_ASSERT_EQUAL_STRING("4:24", w);
    wm::clock(w, sizeof(w), 0);
    TEST_ASSERT_EQUAL_STRING("0:00", w);
    wm::clock(w, sizeof(w), 9999999);
    TEST_ASSERT_EQUAL_STRING("99:59", w);
}

static void test_isometric()
{
    namespace wm = workout_mode;
    TEST_ASSERT_EQUAL(PARAM_ISOMETRIC_MAX_FORCE, mode_value_param(wm::ISOMETRIC));
    TEST_ASSERT_EQUAL(300, wm::step(wm::ISOMETRIC, 400, -1, true, 230, true));
    TEST_ASSERT_EQUAL(400, wm::step(wm::ISOMETRIC, 300, 3, false, 230, true));   // above the max weight setting
    TEST_ASSERT_EQUAL(50, wm::nudge(wm::ISOMETRIC, 50, -1, 230, true));
    TEST_ASSERT_EQUAL(15, wm::ISOMETRIC_RANGES[wm::isometric_index(400)].s);
    TEST_ASSERT_EQUAL(180, wm::ISOMETRIC_RANGES[wm::isometric_index(50)].s);
    // as on the Voltra: 400 lb is "181 kg | 1779 N", and its two results with 60 kg
    TEST_ASSERT_EQUAL(181, wm::isometric_shown(4000, false, true));
    TEST_ASSERT_EQUAL(1779, wm::isometric_shown(4000, true, true));
    TEST_ASSERT_EQUAL(80, wm::isometric_shown(179, true, true));
    TEST_ASSERT_EQUAL(134, wm::isometric_shown(301, true, true));
    TEST_ASSERT_EQUAL(13, wm::percent_of_body(179, 600));
    TEST_ASSERT_EQUAL(22, wm::percent_of_body(301, 600));
    TEST_ASSERT_EQUAL(-1, wm::percent_of_body(301, 0));
    TEST_ASSERT_EQUAL(605, wm::step_body(600, 1, false, true));
    TEST_ASSERT_EQUAL(625, wm::step_body(605, 1, true, true));
    TEST_ASSERT_EQUAL(755, wm::step_body(0, 1, false, true));
    TEST_ASSERT_EQUAL(133, wm::body_lb(wm::step_body(600, 1, false, false)));   // 132 lb + 1

    // captured: opening "Test Settings" on the Voltra turns the workout state to 0
    TEST_ASSERT_EQUAL(8, open_mode(8, -1, 0, false));
    TEST_ASSERT_EQUAL(8, open_mode(0, -1, 8, true));       // screen not read yet
    TEST_ASSERT_EQUAL(8, open_mode(0, 0x39, 8, true));     // or not caught up
    TEST_ASSERT_EQUAL(0, open_mode(0, 0x39, 8, false));
    TEST_ASSERT_EQUAL(8, open_mode(0, 0x42, 8, false));
    TEST_ASSERT_EQUAL(8, open_mode(0, 0x42, 0, false));    // connected with the list open
    TEST_ASSERT_EQUAL(0, open_mode(0, 0, 8, true));        // the menu
    // Something opened over any mode does not close it; the menu does.
    for (int m : {1, 2, 3, 4, 7, 8, 11}) {
        TEST_ASSERT_EQUAL(m, open_mode(0, -1, m, true));
        TEST_ASSERT_EQUAL(m, open_mode(0, 0x10, m, false));   // the cable length
        TEST_ASSERT_EQUAL(0, open_mode(0, 0, m, true));
        TEST_ASSERT_EQUAL(0, open_mode(0, -1, m, false));   // no answer
        TEST_ASSERT_EQUAL(1, open_mode(1, 0x10, m, false)); // another mode
    }
    for (int own : {0x04, 0x07, 0x09, 0x0A, 0x39, 0x3D, 0x44, 0x45}) TEST_ASSERT_TRUE(screen_lags(own));
    TEST_ASSERT_EQUAL(0, open_mode(0, 0x10, -1, false));
    for (int w : {0x46, 0x48, 0x49}) TEST_ASSERT_EQUAL(11, open_mode(0, w, 0, false));
    // captured: weight, band and isokinetic with a window open, then their own screens; not read yet
    for (int ui : {0x0000, 0x0007}) TEST_ASSERT_TRUE(ui_covered(ui));
    for (int ui : {0x0101, 0x0102, 0x0302, 0x0107, 0x0104, 0x050B, -1}) TEST_ASSERT_FALSE(ui_covered(ui));
    TEST_ASSERT_EQUAL(0, open_mode(0, 0, 11, false));   // back in the menu by itself after 30 s
    TEST_ASSERT_EQUAL(3, open_mode(0, 0x3F, -1, false));

    // the captured second test, its ends only
    IsometricTest t;
    const int f[][2] = {{27, 0}, {39, 200}, {79, 300}, {188, 700}, {301, 5300}, {93, 7900}, {67, 8000}, {46, 8100}, {29, 8400}};
    for (auto &x : f) {
        t.feed(x[0], 1000 + x[1], 15);
        TEST_ASSERT_EQUAL(x[1] >= 300 && x[1] <= 8000, t.active());
    }
    TEST_ASSERT_EQUAL(301, t.peak_tenths());
    TEST_ASSERT_INT_WITHIN(100, 7770, t.ms());
    // held past the limit: over, and no new test until the cable is let go
    t.feed(200, 20000, 15);
    t.feed(250, 35000, 15);
    t.feed(300, 35100, 15);
    TEST_ASSERT_FALSE(t.active());
    TEST_ASSERT_EQUAL(250, t.peak_tenths());
    t.feed(20, 36000, 15);
    t.feed(90, 37000, 15);
    TEST_ASSERT_TRUE(t.active());
    TEST_ASSERT_EQUAL(90, t.peak_tenths());

    // the time limit takes one byte: "0F" for 15 s, at the end of a captured reply
    const uint8_t reply[] = {0x00, 0x02, 0x00, 0xd1, 0x53, 0x00, 0xd2, 0x53, 0x0f};
    Packet pkt = {};
    pkt.cmd = CMD_PARAM_READ;
    pkt.payload = reply;
    pkt.payload_len = sizeof(reply);
    ParamValue v[4];
    TEST_ASSERT_EQUAL(2, decode_params(pkt, v, 4));
    TEST_ASSERT_EQUAL(15, v[1].value);

    // captured on leaving the test while loaded, and on loading it
    uint8_t push[] = {0x02, 0x00, 0x89, 0x3e, 0x00, 0x00, 0xb0, 0x4f, 0x00};
    pkt.cmd = CMD_ASYNC_STATE;
    pkt.payload = push;
    pkt.payload_len = sizeof(push);
    TEST_ASSERT_EQUAL(2, decode_params(pkt, v, 4));
    TEST_ASSERT_TRUE(reports_no_mode(v, 2));
    push[4] = 0x81;
    push[8] = 0x08;
    TEST_ASSERT_EQUAL(2, decode_params(pkt, v, 4));
    TEST_ASSERT_FALSE(reports_no_mode(v, 2));
    TEST_ASSERT_FALSE(reports_no_mode(v, 1));   // not mentioned
}

static void test_isokinetic_return()
{
    namespace wm = workout_mode;
    TEST_ASSERT_EQUAL(100, wm::step_return_speed(0, 1, true));     // auto -> 0.1
    TEST_ASSERT_EQUAL(150, wm::step_return_speed(0, 2, false));
    TEST_ASSERT_EQUAL(0, wm::step_return_speed(100, -1, false));   // and back
    TEST_ASSERT_EQUAL(0, wm::step_return_speed(0, -1, false));
    TEST_ASSERT_EQUAL(2000, wm::step_return_speed(1950, 3, true));
    // captured: 20.0 kg = 44 lb, 10.0 kg = 22 lb
    TEST_ASSERT_EQUAL(45, wm::step_load(44, 1, false, wm::ISO_CONST_MAX, true));
    TEST_ASSERT_EQUAL(44, wm::step_load(45, -1, false, wm::ISO_CONST_MAX, true));
    TEST_ASSERT_EQUAL(28, wm::step_load(22, 1, true, wm::ISO_ECC_MAX, true));
    TEST_ASSERT_EQUAL(5, wm::step_load(6, -3, true, wm::ISO_ECC_MAX, true));
    TEST_ASSERT_EQUAL(6, wm::step_load(5, 1, false, wm::ISO_ECC_MAX, true));
    TEST_ASSERT_EQUAL(100, wm::step_load(98, 2, true, wm::ISO_CONST_MAX, true));
    TEST_ASSERT_EQUAL(23, wm::step_load(22, 1, false, wm::ISO_ECC_MAX, false));
    TEST_ASSERT_EQUAL(229, wm::step_load(228, 9, true, wm::ISO_ECC_MAX, true));
    TEST_ASSERT_EQUAL(1040, units::weight_from_lb(229, true));     // as on the Voltra
    TEST_ASSERT_EQUAL(22, wm::newtons(50));
    TEST_ASSERT_EQUAL(1019, wm::newtons(2290));
    TEST_ASSERT_TRUE(wm::shows_live(wm::ISOKINETIC) && !wm::shows_live(wm::WEIGHT));
}

static void test_start_screen_until_a_mode_is_open()
{
    using namespace start_screen;
    // choosing a mode: the Voltra's menu is offered last, and only from a mode
    TEST_ASSERT_EQUAL(8, pick_count(0));
    TEST_ASSERT_EQUAL(8, pick_count(-1));
    TEST_ASSERT_EQUAL(9, pick_count(3));
    TEST_ASSERT_EQUAL(MENU, PICKS[PICK_MAX - 1]);
    TEST_ASSERT_EQUAL(KNOB_SETTINGS, PICKS[PICK_MAX - 2]);
    TEST_ASSERT_EQUAL(0, pick_start(-1));
    TEST_ASSERT_EQUAL(0, pick_start(0));
    TEST_ASSERT_EQUAL(0, pick_start(6));   // Custom Curves is not in the ring
    for (int i = 0; i < PICK_MAX - 2; i++) TEST_ASSERT_EQUAL(i, pick_start(PICKS[i]));
    TEST_ASSERT_EQUAL(0, pick_turn(6, 1, 7));
    TEST_ASSERT_EQUAL(7, pick_turn(0, -1, 8));
    TEST_ASSERT_EQUAL(6, pick_turn(0, -15, 7));
    TEST_ASSERT_TRUE(pick_open(MENU, 0));
    // The arrows: right, then left, no further than set, and still in between.
    TEST_ASSERT_TRUE(swing(0) == 0 && swing(SWING_MS) == 0 && swing(SWING_CYCLE_MS) == 0);
    TEST_ASSERT_TRUE(swing(SWING_MS / 4) > 8 && swing(SWING_MS * 3 / 4) < -8);
    for (uint32_t t = 0; t < SWING_CYCLE_MS; t += 25) TEST_ASSERT_TRUE(fabsf(swing(t)) <= SWING_DEG);
    TEST_ASSERT_FALSE(pick_open(MENU, -1));
    TEST_ASSERT_FALSE(pick_open(4, 0));    // on its way there
    TEST_ASSERT_FALSE(exercise_open(false, -1, false));   // no link
    TEST_ASSERT_FALSE(exercise_open(false, 1, true));     // link lost in a set
    TEST_ASSERT_FALSE(exercise_open(true, -1, false));    // mode not read yet
    TEST_ASSERT_FALSE(exercise_open(true, 0, false));     // the Voltra's menu
    TEST_ASSERT_TRUE(exercise_open(true, 0, true));       // weight on: must stay reachable
    TEST_ASSERT_TRUE(exercise_open(true, 1, false));
    TEST_ASSERT_TRUE(exercise_open(true, 11, false));
    TEST_ASSERT_TRUE(battery_level(9) == Level::Low);
    TEST_ASSERT_TRUE(battery_level(10) == Level::Mid);
    TEST_ASSERT_TRUE(battery_level(24) == Level::Mid);
    TEST_ASSERT_TRUE(battery_level(25) == Level::High);
}

static void test_last_set_is_kept_until_the_next_starts()
{
    set_count::LastSet s;
    s.update(1, 0);                                  // loaded for the first time
    TEST_ASSERT_EQUAL_INT(1, s.shown().set);
    TEST_ASSERT_EQUAL_INT(0, s.shown().reps);
    s.update(1, 7);
    s.update(1, 8);
    s.update(2, 0);                                  // unloaded and loaded again
    TEST_ASSERT_EQUAL_INT(1, s.shown().set);
    TEST_ASSERT_EQUAL_INT(8, s.shown().reps);
    s.update(2, 1);
    TEST_ASSERT_EQUAL_INT(2, s.shown().set);
    TEST_ASSERT_EQUAL_INT(1, s.shown().reps);
    s.update(0, 0);                                  // disconnected
    TEST_ASSERT_EQUAL_INT(0, s.shown().set);
    TEST_ASSERT_EQUAL_INT(0, s.shown().reps);
}

static void test_power_save_levels()
{
    using namespace power_save;
    TEST_ASSERT_EQUAL_UINT8(FULL, target(0, false));
    TEST_ASSERT_EQUAL_UINT8(FULL, target(14999, false));
    TEST_ASSERT_EQUAL_UINT8(DIM, target(15000, false));
    TEST_ASSERT_EQUAL_UINT8(DIM, target(119999, false));
    TEST_ASSERT_EQUAL_UINT8(0, target(120000, false));
    TEST_ASSERT_EQUAL_UINT8(DIM, target(3600000, true));   // loaded: never dark
    // down gradually and exactly to the target, up at once
    uint8_t v = FULL;
    int n = 0;
    while (v != DIM && n < 1000) { v = step(v, DIM); n++; }
    TEST_ASSERT_EQUAL_INT(FULL - DIM, n);
    while (v != 0 && n < 1000) { v = step(v, 0); n++; }
    TEST_ASSERT_EQUAL_UINT8(0, v);
    TEST_ASSERT_EQUAL_UINT8(FULL, step(0, FULL));
}

static void test_knob_gate_needs_two_detents()
{
    knobstep::DetentGate g;
    TEST_ASSERT_EQUAL_INT(0, g.feed(1, 5000));    // a stray click does nothing
    TEST_ASSERT_EQUAL_INT(0, g.feed(1, 6000));    // nor does another one a second later
    TEST_ASSERT_EQUAL_INT(1, g.feed(1, 6500));    // two in a row are a step
    TEST_ASSERT_EQUAL_INT(0, g.feed(1, 6600));
    TEST_ASSERT_EQUAL_INT(0, g.feed(-1, 6700));   // turning back starts again
    TEST_ASSERT_EQUAL_INT(-1, g.feed(-1, 6800));
    TEST_ASSERT_EQUAL_INT(-2, g.feed(-5, 6900));  // a fast batch, one left over
    TEST_ASSERT_EQUAL_INT(-1, g.feed(-1, 7000));
    g.set(knobstep::Clicks::Every);
    TEST_ASSERT_EQUAL_INT(1, g.feed(1, 9000));
    TEST_ASSERT_EQUAL_INT(1, g.feed(1, 9100));
    TEST_ASSERT_EQUAL_INT(-3, g.feed(-3, 9200));
    g.set(knobstep::Clicks::TwoThenEach);
    TEST_ASSERT_EQUAL_INT(0, g.feed(1, 9300));
    TEST_ASSERT_EQUAL_INT(1, g.feed(1, 9400));    // the second click starts
    TEST_ASSERT_EQUAL_INT(1, g.feed(1, 9500));    // then each one
    TEST_ASSERT_EQUAL_INT(2, g.feed(2, 10400));
    TEST_ASSERT_EQUAL_INT(0, g.feed(-1, 10500));  // turning back starts again
    TEST_ASSERT_EQUAL_INT(-1, g.feed(-1, 10600));
    TEST_ASSERT_EQUAL_INT(0, g.feed(-1, 11600));  // and so does a pause
    TEST_ASSERT_EQUAL_INT(-3, g.feed(-3, 11700)); // four clicks, the first one spent
    using namespace power_save;
    TEST_ASSERT_EQUAL(255, level_of(100));
    TEST_ASSERT_EQUAL(255, target(0, false, 255));
    TEST_ASSERT_EQUAL(DIM, target(DIM_AFTER_MS, false, 255));   // dims and turns off as before
    TEST_ASSERT_EQUAL(0, target(OFF_AFTER_MS, false, 255));
    uint8_t lit = 255;
    int ticks = 0;
    while (lit != DIM && ticks < 100) lit = power_save::step(lit, DIM, 255), ticks++;
    TEST_ASSERT_INT_WITHIN(5, 26, ticks);                       // over 0.6 s from any brightness
    TEST_ASSERT_EQUAL(255, power_save::step(DIM, 255, 255));
}

static void test_mode_amount_matches_the_voltra()
{
    using namespace mode_amount;
    // base lb, set %, lb the Voltra applied (captured, 229 lb maximum)
    const int seen[][3] = {{176, 25, 44}, {182, 25, 46}, {184, 25, 45}, {187, 25, 42}, {193, 25, 36},
                           {198, 25, 31}, {204, 25, 25}, {209, 25, 20}, {215, 25, 14}, {220, 25, 9},
                           {226, 25, 3},  {229, 25, 0},  {176, 15, 26}, {182, 15, 27}, {187, 15, 28},
                           {193, 15, 29}, {198, 15, 30}, {204, 15, 25}, {40, 25, 10}};
    for (auto &s : seen) TEST_ASSERT_EQUAL_INT(s[2], applied_lb(s[0], 229, s[1]));
    // what its screen showed
    TEST_ASSERT_EQUAL_INT(25, shown_pct(176, 229, 25));
    TEST_ASSERT_EQUAL_INT(24, shown_pct(184, 229, 25));
    TEST_ASSERT_EQUAL_INT(22, shown_pct(187, 229, 25));
    TEST_ASSERT_EQUAL_INT(15, shown_pct(198, 229, 25));
    TEST_ASSERT_EQUAL_INT(4, shown_pct(220, 229, 25));
    // negative eccentric takes weight off: no limit
    TEST_ASSERT_EQUAL_INT(-20, shown_pct(229, 229, -20));
    TEST_ASSERT_EQUAL_INT(-46, applied_lb(229, 229, -20));
}

static void test_two_modes_share_the_room()
{
    using namespace mode_amount;
    // captured: 25 % each at 183 lb, 229 lb maximum -> 23 + 23
    TEST_ASSERT_EQUAL_INT(23, applied_lb(183, 229, 25, 25));
    TEST_ASSERT_EQUAL_INT(12, shown_pct(183, 229, 25, 25));
    TEST_ASSERT_EQUAL_INT(25, shown_pct(132, 229, 25, 25));   // 60 kg: both in full
    TEST_ASSERT_EQUAL_INT(7, shown_pct(198, 229, 25, 25));
    // different ones: in full while both fit, else in proportion
    TEST_ASSERT_EQUAL_INT(40, shown_pct(100, 229, 40, 10));
    TEST_ASSERT_EQUAL_INT(20, applied_lb(199, 229, 40, 20));
    TEST_ASSERT_EQUAL_INT(10, applied_lb(199, 229, 20, 40));
    // a negative eccentric leaves the other alone
    TEST_ASSERT_EQUAL_INT(15, shown_pct(198, 229, 25, -20));
    // what is sent always fits, so the Voltra has nothing to cut
    for (int base = 5; base <= 229; base++) {
        for (int a = 5; a <= 100; a += 5) {
            for (int b = 5; b <= 60; b += 5) {
                const int pa = shown_pct(base, 229, a, b), pb = shown_pct(base, 229, b, a);
                TEST_ASSERT_LESS_OR_EQUAL_INT(room_lb(base, 229), nominal_lb(base, pa) + nominal_lb(base, pb));
            }
        }
    }
}

static void test_mode_keeper()
{
    mode_amount::Keeper k;
    k.wrote(25, 25, 1000);                          // fits: nothing to remember
    TEST_ASSERT_FALSE(k.active());
    TEST_ASSERT_EQUAL_INT(15, k.adopt(15, 9000));   // so a value set on the Voltra shows
    k.wrote(25, 7, 1000);                           // two modes at 198 lb
    TEST_ASSERT_TRUE(k.active());
    TEST_ASSERT_EQUAL_INT(25, k.adopt(15, 2000));   // old report, before the write took
    TEST_ASSERT_EQUAL_INT(25, k.adopt(7, 9000));
    TEST_ASSERT_TRUE(k.active());
    TEST_ASSERT_EQUAL_INT(0, k.adopt(0, 9000));     // switched off on the Voltra
    TEST_ASSERT_FALSE(k.active());
    k.wrote(25, 0, 1000);                           // at the maximum nothing fits
    TEST_ASSERT_EQUAL_INT(25, k.adopt(0, 9000));
    k.wrote(25, 25, 9000);                          // written in full lower down: done
    TEST_ASSERT_FALSE(k.active());
    k.wrote(0, 0, 9000);                            // switched off on the knob
    TEST_ASSERT_FALSE(k.active());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(test_weight_frames_match_captures);
    RUN_TEST(test_fitness_mode_loaded_includes_idle);
    RUN_TEST(test_direct_load_trigger_frame);
    RUN_TEST(test_auto_load_phases);
    RUN_TEST(test_workout_status_frames);
    RUN_TEST(test_max_weight_setting);
    RUN_TEST(test_live_force_from_rep_telemetry);
    RUN_TEST(test_cable_pulled_out_from_set_length);
    RUN_TEST(test_chains_frame_matches_capture);
    RUN_TEST(test_load_unload_frames_match_captures);
    RUN_TEST(test_param_read_frame_matches_capture);
    RUN_TEST(test_app_hello_matches_capture);
    RUN_TEST(test_bootstrap_constants_have_valid_crcs);
    RUN_TEST(test_eccentric_frame_round_trips);
    RUN_TEST(test_parse_async_state_push);
    RUN_TEST(test_decode_param_read_response_with_status_byte);
    RUN_TEST(test_assembler_handles_fragments_and_packing);
    RUN_TEST(test_rep_telemetry);
    RUN_TEST(test_activation);
    RUN_TEST(test_fine_steps_are_one_pound);
    RUN_TEST(test_coarse_steps_snap_to_multiples_of_five);
    RUN_TEST(test_coarse_steps_snap_correctly_below_zero);
    RUN_TEST(test_slow_turn_stays_fine);
    RUN_TEST(test_fast_turn_becomes_coarse);
    RUN_TEST(test_several_detents_in_one_poll_are_coarse);
    RUN_TEST(test_pause_returns_to_fine);
    RUN_TEST(test_hysteresis_holds_mode_in_the_dead_band);
    RUN_TEST(test_direction_reversal_keeps_stepping_sane);
    RUN_TEST(test_kg_matches_what_the_voltra_stores);
    RUN_TEST(test_every_half_kg_survives_the_round_trip_through_pounds);
    RUN_TEST(test_kg_steps_are_two_and_a_half_and_five_kilograms);
    RUN_TEST(test_lb_mode_steps);
    RUN_TEST(test_value_text);
    RUN_TEST(test_kg_minimum_is_two_kilograms_as_on_the_voltra);
    RUN_TEST(test_battery_is_steady_with_noisy_readings);
    RUN_TEST(test_battery_follows_discharge);
    RUN_TEST(test_battery_usb_power_and_unplugging);
    RUN_TEST(test_power_save_levels);
    RUN_TEST(test_pulled_distance);
    RUN_TEST(test_distance_between_totals);
    RUN_TEST(test_sled_goal);
    RUN_TEST(test_other_workout_modes);
    RUN_TEST(test_resistance_band);
    RUN_TEST(test_damper);
    RUN_TEST(test_isometric);
    RUN_TEST(test_cardio);
    RUN_TEST(test_isokinetic_return);
    RUN_TEST(test_start_screen_until_a_mode_is_open);
    RUN_TEST(test_last_set_is_kept_until_the_next_starts);
    RUN_TEST(test_knob_gate_needs_two_detents);
    RUN_TEST(test_mode_amount_matches_the_voltra);
    RUN_TEST(test_two_modes_share_the_room);
    RUN_TEST(test_mode_keeper);
    RUN_TEST(test_load_is_given_up_once_let_go);
    RUN_TEST(test_signed_amount_turns_through_zero);
    return UNITY_END();
}
