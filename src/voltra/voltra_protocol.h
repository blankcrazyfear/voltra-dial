#pragma once
/*
 * Beyond Power Voltra BLE protocol (community reverse engineering).
 *
 * Frame layout (all multi-byte fields little-endian):
 *   [0]     0x55 magic
 *   [1]     frame length (low byte; type 0x05/0x09 frames add 0x100)
 *   [2]     frame type (0x04 = app write)
 *   [3]     CRC-8 over bytes 0..2
 *   [4]     sender   (0xAA = app)
 *   [5]     receiver (0x10 = Voltra)
 *   [6..7]  sequence number
 *   [8..9]  protocol id (0x0020)
 *   [10]    command id
 *   [11..]  payload
 *   [-2..]  CRC-16 over everything before it
 *
 * Sources: dylanmaniatakes/Beyond-Power-HomeAssistant and
 * dylanmaniatakes/Beyond-Power-Voltra-Android (iOS PacketLogger captures),
 * jpamorgan/voltra-sdk (captured command tables).
 *
 * This file has no Arduino/ESP dependencies so it can be unit-tested on the host.
 */
#include <stddef.h>
#include <stdint.h>

namespace voltra {

// ---------------------------------------------------------------------------
// BLE identifiers
// ---------------------------------------------------------------------------
constexpr const char *SERVICE_UUID        = "e4dada34-0867-8783-9f70-2ca29216c7e4";
constexpr const char *CHAR_COMMAND_UUID   = "55ca1e52-7354-25de-6afc-b7df1e8816ac";  // notify: responses / telemetry
constexpr const char *CHAR_NOTIFY_UUID    = "ca94658c-0525-5046-e78b-5391b65f47ad";  // notify
constexpr const char *CHAR_TRANSPORT_UUID = "a010891d-f50f-44f0-901f-9a2421a9e050";  // write (+notify)
constexpr const char *DEVICE_NAME_PREFIX  = "VTR-";

// ---------------------------------------------------------------------------
// Frame constants
// ---------------------------------------------------------------------------
constexpr uint8_t  FRAME_MAGIC              = 0x55;
constexpr uint8_t  FRAME_TYPE_APP_WRITE     = 0x04;
constexpr uint8_t  FRAME_TYPE_EXT_APP_WRITE = 0x05;
constexpr uint8_t  APP_SENDER               = 0xAA;
constexpr uint8_t  DEVICE_RECEIVER          = 0x10;
constexpr uint16_t PROTO                    = 0x0020;
constexpr size_t   FRAME_OVERHEAD           = 13;   // header (11) + crc16 (2)
constexpr size_t   MIN_FRAME                = 13;
constexpr size_t   MAX_FRAME                = 512;

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------
constexpr uint8_t CMD_PARAM_READ      = 0x0F;
constexpr uint8_t CMD_ASYNC_STATE     = 0x10;
constexpr uint8_t CMD_PARAM_WRITE     = 0x11;
constexpr uint8_t CMD_SERIAL_INFO     = 0x19;
constexpr uint8_t CMD_HANDSHAKE_CHECK = 0x27;
constexpr uint8_t CMD_DEVICE_NAME     = 0x4F;
constexpr uint8_t CMD_COMMON_STATE    = 0x74;
constexpr uint8_t CMD_FIRMWARE_INFO   = 0x77;
constexpr uint8_t CMD_TELEMETRY       = 0xAA;
constexpr uint8_t CMD_VENDOR          = 0xAA;   // app -> device: vendor sub-commands (first payload byte)

// Vendor sub-commands (payload of a CMD_VENDOR frame), from the Beyond-Power-Voltra-Android port.
constexpr uint8_t VENDOR_DIRECT_LOAD    = 0x12;   // start the Voltra's auto load ("direct load")
constexpr uint8_t VENDOR_STATE_REFRESH  = 0x13;   // + 0x01: refresh the vendor state stream
constexpr uint8_t CMD_ACTIVATION      = 0xAB;

// ---------------------------------------------------------------------------
// Parameters (subset we use; the registry in the .cpp knows the sizes of more)
// ---------------------------------------------------------------------------
constexpr uint16_t PARAM_BMS_RSOC_LEGACY            = 0x1B5D;  // u8  battery %
constexpr uint16_t PARAM_BP_RUNTIME_POSITION_CM     = 0x3E82;  // i16 cable position
constexpr uint16_t PARAM_BP_RUNTIME_WIRE_WEIGHT_LBS = 0x3E83;  // i16 live force on cable
constexpr uint16_t PARAM_BP_BASE_WEIGHT             = 0x3E86;  // u16 target weight (lb)
constexpr uint16_t PARAM_BP_CHAINS_WEIGHT           = 0x3E87;  // u16 chains (lb)
constexpr uint16_t PARAM_BP_ECCENTRIC_WEIGHT        = 0x3E88;  // i16 eccentric +/- (lb)
constexpr uint16_t PARAM_BP_SET_FITNESS_MODE        = 0x3E89;  // u16 0 unloaded, 1 loaded idle, 5 set active
constexpr uint16_t PARAM_BMS_RSOC                   = 0x4E2D;  // u8  battery %
constexpr uint16_t PARAM_FITNESS_WORKOUT_STATE      = 0x4FB0;  // u8  the workout mode, see WORKOUT_STATE_*

// The main setting of the other workout modes. Never pushed, so polled while in the mode.
constexpr uint16_t PARAM_BAND_MAX_FORCE             = 0x5362;  // u16 resistance band, lb
constexpr uint16_t PARAM_BAND_INVERSE               = 0x52E3;  // u8  1 = resistance falls as the cable comes out
constexpr uint16_t PARAM_BAND_CURVE                 = 0x5361;  // u8  1 = logarithm, 0 = power law
constexpr uint16_t PARAM_BAND_LEN_BY_ROM            = 0x53B6;  // u8  1 = stretch set by the first rep, 0 = band length
constexpr uint16_t PARAM_BAND_LEN_CM                = 0x53B7;  // u16 band length, cm
constexpr uint16_t PARAM_ISOKINETIC_SPEED           = 0x5350;  // u32 mm/s
// Isokinetic: what happens on the way back in.
constexpr uint16_t PARAM_ISO_ECC_MODE               = 0x5410;  // u8  0 = isokinetic, 1 = constant resistance
constexpr uint16_t PARAM_ISO_ECC_SPEED              = 0x5411;  // u16 mm/s, 0 = auto
constexpr uint16_t PARAM_ISO_ECC_CONST              = 0x5412;  // u16 lb, constant resistance
constexpr uint16_t PARAM_ISO_ECC_MAX                = 0x5413;  // u16 lb, max eccentric load (isokinetic)
// Both undocumented, found by sweeping while they were switched on the Voltra.
constexpr uint16_t PARAM_SLED_WEIGHT                = 0x5513;  // u32: custom weight in lb, HYROX preset in the top byte
constexpr int sled_custom_lb(int v) { return v & 0xFFFF; }
constexpr int sled_preset(int v) { return (v >> 24) & 0xFF; }   // 0 = custom
/**
 * u32, undocumented: sled pull's own ("Custom") distance, 0.1 m, and in the top byte what is run:
 * 0 Just Pull, 1 the custom distance, 2 = 12.5 m, 3 = 25 m, 4 = 50 m (all captured).
 * SCREEN_SWITCH_START_SLED starts that.
 */
constexpr uint16_t PARAM_SLED_DISTANCE              = 0x5514;
constexpr int sled_custom_distance(int v) { return v & 0xFFFF; }
/** By the place in workout_mode::distance's list; -1 = Just Pull. */
constexpr int sled_distance_value(int index, int custom)
{
    return (index < 0 ? 0 : index < 3 ? index + 2 : 1) << 24 | (custom & 0xFFFF);
}
constexpr uint16_t PARAM_ISO_ECC_HOLD               = 0x5509;  // u8  1 = "Eccentric Hold"
constexpr uint16_t PARAM_ISO_METRIC                 = 0x5347;  // u8  "Metrics": 1 = weight, 0 = force (N)
// Damper
constexpr uint16_t PARAM_DAMPER_LEVEL               = 0x5103;  // u8  level I to X as 0 to 9
constexpr uint16_t PARAM_RESISTANCE_EXPERIENCE      = 0x52CA;  // u8  1 = standard, 0 = intense
// Isometric Test. The Voltra offers five pairs of the first two, see workout_mode.h.
constexpr uint16_t PARAM_ISOMETRIC_MAX_FORCE        = 0x5431;  // u16 lb, 50 to 400
constexpr uint16_t PARAM_ISOMETRIC_MAX_DURATION     = 0x53D2;  // u8  s
constexpr uint16_t PARAM_ISOMETRIC_METRIC           = 0x53D1;  // u8  1 = weight, 0 = force (N)
constexpr uint16_t PARAM_BODY_WEIGHT_100G           = 0x535B;  // u16 0.1 kg, for the peak in % of it
// Cardio: rowing and skiing, each with its own resistance level. Levels 1 to 10 as 0 to 9.
constexpr uint16_t PARAM_CARDIO_ACTIVITY            = 0x54F5;  // u8  0 = row, 1 = ski
constexpr uint16_t PARAM_ROW_LEVEL                  = 0x53A7;  // u8
constexpr uint16_t PARAM_AUTO_UNLOAD_REPS           = 0x5414;  // u8  weight and band: lets go after so many reps, 0 = off
constexpr uint16_t PARAM_AUTO_UNLOAD_HOLD           = 0x5415;  // u8  the same after holding still so many seconds, 0 = off
/** u32, not pushed: how the holding goes, the state in the top byte and ms in the low three. */
constexpr uint16_t PARAM_AUTO_UNLOAD_HOLDING_ST    = 0x54DE;
constexpr int HOLDING_IDLE = 0, HOLDING_COUNTS = 1, HOLDING_DONE = 2;
/** The two ways the Voltra lets go of the weight by itself, in weight training and with the band. */
enum AutoUnload { UNLOAD_REPS, UNLOAD_HOLD, UNLOAD_KINDS };
constexpr uint16_t UNLOAD_PARAMS[UNLOAD_KINDS] = {PARAM_AUTO_UNLOAD_REPS, PARAM_AUTO_UNLOAD_HOLD};
constexpr int UNLOAD_MAX[UNLOAD_KINDS] = {30, 10};
constexpr uint16_t PARAM_SKI_LEVEL                  = 0x5522;  // u8
constexpr uint16_t PARAM_ROW_WEAR                   = 0x53AE;  // u8  "Simulated Wear Level", rowing only
constexpr int CARDIO_LEVELS = 10;
/** Opens a screen on the Voltra. This one starts "Just Row" or "Just Ski" (Home Assistant port). */
constexpr uint16_t PARAM_SCREEN_SWITCH              = 0x5165;  // u32
constexpr uint32_t SCREEN_SWITCH_START_CARDIO       = 0x01003E03;
constexpr uint32_t SCREEN_SWITCH_START_SLED         = 0x01004503;   // likewise with sled pull's running screen (tried): what PARAM_SLED_DISTANCE says
/**
 * Cardio with a distance, by its place in the list on the Voltra: 50 to 5000 m are 6 to 11
 * (from the Android port, tried). Sled pull takes no such number, see PARAM_SLED_DISTANCE.
 */
constexpr uint32_t cardio_distance_switch(int index) { return (SCREEN_SWITCH_START_CARDIO & 0xFFFFFF00) | (uint32_t)(6 + index); }
/**
 * Which telemetry the Voltra sends, a bit each. It starts as 0x77. Captured by trying the
 * bits the official app sets: bit 12 is the rowing summary, sent along with the rest.
 */
constexpr uint16_t PARAM_TELEMETRY_SUBSCRIBE        = 0x5183;  // u32
constexpr uint32_t TELEMETRY_WITH_CARDIO            = 0x00001077;
/** Index into the isokinetic ones above. */
enum IsoSetting { ISO_MODE, ISO_SPEED, ISO_CONST, ISO_MAX, ISO_HOLD, ISO_METRIC, ISO_SETTINGS };
constexpr uint16_t ISO_PARAMS[ISO_SETTINGS] = {PARAM_ISO_ECC_MODE, PARAM_ISO_ECC_SPEED, PARAM_ISO_ECC_CONST,
                                               PARAM_ISO_ECC_MAX, PARAM_ISO_ECC_HOLD, PARAM_ISO_METRIC};
/**
 * The Voltra's cable length setting, in cm. Captured: 0, 50 (set to 20 in), 37 (15 in).
 * BP_RUNTIME_POSITION_CM counts from fully retracted, so a resting cable reads this.
 */
constexpr uint16_t PARAM_MC_DEFAULT_OFFLEN_CM       = 0x506A;  // u16 cm
constexpr uint16_t PARAM_FITNESS_ASSIST_MODE        = 0x5106;  // u8
constexpr uint16_t PARAM_FITNESS_INVERSE_CHAIN      = 0x53B0;  // u8  1 = inverse chains

/**
 * The vendor dictionary describes this as how chains/eccentric adapt when the base weight
 * changes. It is NOT the Voltra's lb/% setting (that is PARAM_ACCESSORY_DISPLAY_PCT): it
 * stayed 0 in both modes. Unused.
 */
constexpr uint16_t PARAM_WEIGHT_TRAINING_EXTRA_MODE = 0x53C6;  // u8

// Accessory amounts as percent x 100 (2500 = 25.00%). The dictionary also lists 16-bit
// variants (0x5189 / 0x518A); they stay 0 on current firmware and are not used.
constexpr uint16_t PARAM_CHAINS_PCT_X100_S32    = 0x54DA;  // i32
constexpr uint16_t PARAM_ECCENTRIC_PCT_X100_S32 = 0x53D0;  // i32
constexpr uint16_t PARAM_MAX_CHAINS_PCT         = 0x54D4;  // u8  100..128
constexpr uint16_t PARAM_MAX_ECCENTRIC_PCT      = 0x5319;  // u8  60..100

/**
 * Mountain accessory. Undocumented: newer than the vendor dictionary, found by sweeping
 * the unlisted ids in 0x5300-0x57FF (env:remote_diag) while switching modes on the Voltra.
 *
 * 1 selects Mountain, 0 selects plain chains; polarity confirmed by writing it and
 * watching the Voltra's own screen. It shapes the chains resistance, so it acts on the
 * chains amount, and the device keeps the selection even while chains are off. It is
 * never pushed asynchronously, so it has to be polled.
 */
constexpr uint16_t PARAM_MOUNTAIN_CURVE = 0x556F;   // u8  1 = mountain, 0 = chains

/**
 * Auto load ("direct load"): after the trigger, the Voltra waits for the cable to be
 * pulled out and held, counts down, then loads. These report its progress.
 */
constexpr uint16_t PARAM_DIRECT_LOAD_SAFETY_CHECK     = 0x538D;  // u8  1 = safety check enabled
constexpr uint16_t PARAM_DIRECT_LOAD_SAFETY_ST        = 0x53C7;  // u8  progress, see DIRECT_LOAD_ST_*
constexpr uint16_t PARAM_DIRECT_LOAD_COUNTDOWN_MS     = 0x53C8;  // u16 countdown to load, 3000..0
constexpr uint16_t PARAM_DIRECT_LOAD_SAFETY_CTRL      = 0x53C9;  // u8  see DIRECT_LOAD_CTRL_*

// PARAM_DIRECT_LOAD_SAFETY_CTRL values, captured by writing each during an auto load with
// the cable out: 1 cancelled it (nothing loaded), 2 skipped the countdown and loaded at
// once (the Voltra's own "direct load"), 3 had no effect.
constexpr uint8_t DIRECT_LOAD_CTRL_CANCEL = 1;
constexpr uint8_t DIRECT_LOAD_CTRL_BYPASS = 2;

/**
 * How far past its set length (PARAM_MC_DEFAULT_OFFLEN_CM) the cable must be to count as
 * pulled out, when a plain load would be refused. Captured: BP_RUNTIME_POSITION_CM reads the
 * set length at rest (0, 50, 38 cm) and 40-59 cm beyond it pulled out, also while unloaded.
 */
constexpr int CABLE_OUT_MIN_CM = 10;

/** Whether the cable is pulled out past its resting length (rest_cm < 0: not known, use 0). */
constexpr bool cable_pulled_out(int position_cm, int rest_cm)
{
    return position_cm - (rest_cm > 0 ? rest_cm : 0) >= CABLE_OUT_MIN_CM;
}

/**
 * The Voltra's own lb/% setting for how accessories are shown. Undocumented, found the
 * same way as Mountain: the one register that followed the setting in a sweep. Display
 * only: the accessory amounts are always stored as percentages. Not pushed; polled.
 */
constexpr uint16_t PARAM_ACCESSORY_DISPLAY_PCT = 0x5569;   // u8  1 = percent, 0 = pounds

/**
 * The Voltra's own lb/kg setting. Undocumented. Captured: 1 while the Voltra showed kg,
 * 0 after switching it to lb, 1 again after switching back. Display only: the weight
 * registers stay in whole pounds in both modes. In kg mode the Voltra steps 0.5 kg and
 * stores the nearest pound (20.0 kg -> 44, 20.5 -> 45, 21.0 -> 46, 22.5 -> 50).
 */
constexpr uint16_t PARAM_WEIGHT_UNIT_KG = 0x506E;   // u32 1 = kg, 0 = lb

/**
 * The Voltra's own maximum-weight setting, in lb. Captured: it follows the setting on the
 * Voltra exactly (250 -> 180 -> 220 -> 250). The vendor dictionary says 10..200, which is
 * out of date: firmware with the 250 lb limit stores 250 here. Not pushed; polled.
 */
constexpr uint16_t PARAM_MAX_ALLOWED_FORCE      = 0x5314;  // u16 lb

// Overdrive (the 250 lb upgrade). OVERDRIVE_USER_CFG_FORCE_MAX sounds like the limit but is
// not answered on current firmware; the limit is PARAM_MAX_ALLOWED_FORCE.
constexpr uint16_t PARAM_OVERDRIVE_FORCE_MAX    = 0x541E;  // u16 lb, unused
constexpr uint16_t PARAM_OVERDRIVE_AVAILABLE    = 0x5421;  // u8, 1 on overdrive firmware
constexpr uint16_t PARAM_OVERDRIVE_ACTIVE       = 0x541D;  // u8

/**
 * Fitness mode as the Voltra reports it: 0 = unloaded, 1 = loaded but idle (just loaded,
 * or resting between sets), 5 = loaded with a set active. The device drops from 5 to 1 on
 * its own when a set ends, and after a weight or accessory change. Writing 5 loads (from
 * 0 it steps through 1 first) and writing 4 unloads.
 */
constexpr uint16_t FITNESS_MODE_UNLOADED        = 0x0000;
constexpr uint16_t FITNESS_MODE_STRENGTH_IDLE   = 0x0001;
constexpr uint16_t FITNESS_MODE_STRENGTH_READY  = 0x0004;
constexpr uint16_t FITNESS_MODE_STRENGTH_LOADED = 0x0005;
/** Set along with the above while Isometric Test is loaded: 0x81 (captured), 0x85 (Android port). */
constexpr int FITNESS_MODE_TEST_FLAG = 0x80;
/** The same in Cardio: 0x11 from start to finish (captured), 0x15 (Android port). */
constexpr int FITNESS_MODE_CARDIO_FLAG = 0x10;
/** True for both loaded states: a set active, or idle/resting with the weight on. */
constexpr bool fitness_mode_loaded(int mode)
{
    const int m = mode & 0xFF & ~(FITNESS_MODE_TEST_FLAG | FITNESS_MODE_CARDIO_FLAG);
    return mode >= 0 && (m == FITNESS_MODE_STRENGTH_LOADED || m == FITNESS_MODE_STRENGTH_IDLE);
}

/**
 * Auto load. Captured on this firmware: the Voltra enters 0x23 when auto load starts and
 * stays there once it has loaded, so PARAM_DIRECT_LOAD_SAFETY_ST tells the phases apart.
 * The Android port lists 0x26 / 0x27 for its firmware; they are treated the same way.
 */
constexpr uint16_t FITNESS_MODE_AUTO_LOAD          = 0x0023;
constexpr uint16_t FITNESS_MODE_DIRECT_LOAD_READY  = 0x0026;
constexpr uint16_t FITNESS_MODE_DIRECT_LOAD_ACTIVE = 0x0027;

// PARAM_DIRECT_LOAD_SAFETY_ST during auto load (captured)
constexpr int DIRECT_LOAD_ST_WAITING   = 11;   // waiting for the cable to be pulled out
constexpr int DIRECT_LOAD_ST_COUNTDOWN = 12;   // held: counting down (restarts if it moves)
constexpr int DIRECT_LOAD_ST_ENGAGING  = 13;   // countdown done, weight coming on
constexpr int DIRECT_LOAD_ST_LOADED    = 14;   // loaded

constexpr bool fitness_mode_is_auto_load(int mode)
{
    return mode >= 0 && ((mode & 0xFF) == FITNESS_MODE_AUTO_LOAD ||
                         (mode & 0xFF) == FITNESS_MODE_DIRECT_LOAD_READY ||
                         (mode & 0xFF) == FITNESS_MODE_DIRECT_LOAD_ACTIVE);
}

/** Weight on: a set active, idle/resting, or an auto load that has finished its countdown. */
constexpr bool voltra_loaded(int mode, int direct_load_st)
{
    return fitness_mode_loaded(mode) ||
           (fitness_mode_is_auto_load(mode) && direct_load_st >= DIRECT_LOAD_ST_ENGAGING);
}

/** Auto load started but not yet loaded: waiting for the pull, or counting down. */
constexpr bool voltra_auto_loading(int mode, int direct_load_st)
{
    return fitness_mode_is_auto_load(mode) && direct_load_st < DIRECT_LOAD_ST_ENGAGING;
}


constexpr uint8_t WORKOUT_STATE_INACTIVE = 0x00;
constexpr uint8_t WORKOUT_STATE_ACTIVE   = 0x01;   // weight training
constexpr uint8_t WORKOUT_STATE_BAND       = 0x02;
constexpr uint8_t WORKOUT_STATE_CARDIO     = 0x03;
constexpr uint8_t WORKOUT_STATE_DAMPER = 0x04;
constexpr uint8_t WORKOUT_STATE_ISOKINETIC = 0x07;
constexpr uint8_t WORKOUT_STATE_ISOMETRIC  = 0x08;
/**
 * The screen the Voltra shows. Captured: 0 menu, 0x39 isometric test, 0x3A a test running,
 * 0x42 its "Test Settings" (the list of force ranges), where the workout state reads 0.
 */
constexpr uint16_t PARAM_SCREEN_ID       = 0x5011;  // u8, not pushed
constexpr int SCREEN_ISOMETRIC           = 0x39;
constexpr int SCREEN_ISOMETRIC_RUNNING   = 0x3A;
constexpr int SCREEN_ISOMETRIC_SETTINGS  = 0x42;
constexpr int SCREEN_CARDIO              = 0x3D;
constexpr int SCREEN_CARDIO_RUNNING      = 0x3E;   // 0x30 in its settings, where the workout state reads 0 too
/**
 * A mode's own screen, or -1 for not read yet: an id that has yet to follow the workout state
 * going to 0. Captured: 4 weight training, 7 isokinetic, 9 band, 0x0A damper, 0x44 and 0x45 sled pull.
 */
constexpr bool screen_lags(int screen)
{
    return screen < 0 || screen == 0x04 || screen == 0x07 || screen == 0x09 || screen == 0x0A ||
           screen == SCREEN_ISOMETRIC || screen == SCREEN_ISOMETRIC_RUNNING ||
           screen == SCREEN_CARDIO || screen == SCREEN_CARDIO_RUNNING || screen == 0x44 || screen == 0x45;
}
/**
 * FITNESS_ONGOING_UI, u16, not pushed: the mode in the low byte and in the high one what its
 * screen is doing (captured: 1 ready, 3 in a set, 5 between sets), 0 with something open over
 * it. The only sign of that in the modes whose workout state stays: weight, band, damper, isokinetic.
 */
constexpr uint16_t PARAM_ONGOING_UI = 0x5467;
constexpr bool ui_covered(int ongoing_ui) { return ongoing_ui >= 0 && (ongoing_ui >> 8) == 0; }
/**
 * The mode a window belongs to, 0 if any could have opened it (captured): Test Settings of the
 * isometric test, cardio's settings and history, sled pull's history and weight.
 */
constexpr int mode_of_window(int screen)
{
    return screen == SCREEN_ISOMETRIC_SETTINGS                         ? 8
           : screen == 0x30 || screen == 0x3F                          ? 3
           : screen == 0x46 || screen == 0x48 || screen == 0x49        ? 11
                                                                       : 0;
}
/**
 * The mode that is really open. `reported` is the workout state, `screen` the screen id or -1
 * if not read since, `current` the mode so far. The state also goes to 0 when something is
 * opened over the mode on the Voltra (its settings, the history, the cable length): the mode
 * is left only for the menu, screen 0. With `waiting`, a screen id that has not caught up yet
 * does not decide either.
 */
constexpr int open_mode(int reported, int screen, int current, bool waiting)
{
    return reported != 0                         ? reported
           : mode_of_window(screen)              ? mode_of_window(screen)   // also when connecting with it open
           : current <= 0 || screen == 0         ? 0
           : screen_lags(screen) && !waiting     ? 0
                                                 : current;
}
constexpr uint8_t WORKOUT_STATE_SLED       = 0x0B;   // captured; not in any other project

/** The parameter holding a mode's main setting, 0 if the knob does not know it. */
constexpr uint16_t mode_value_param(int workout_state)
{
    return workout_state == WORKOUT_STATE_BAND         ? PARAM_BAND_MAX_FORCE
           : workout_state == WORKOUT_STATE_ISOKINETIC ? PARAM_ISOKINETIC_SPEED
           : workout_state == WORKOUT_STATE_DAMPER     ? PARAM_DAMPER_LEVEL
           : workout_state == WORKOUT_STATE_ISOMETRIC  ? PARAM_ISOMETRIC_MAX_FORCE
           : workout_state == WORKOUT_STATE_CARDIO     ? PARAM_ROW_LEVEL   // or PARAM_SKI_LEVEL
           : workout_state == WORKOUT_STATE_SLED       ? PARAM_SLED_WEIGHT
                                                       : 0;
}

constexpr int MIN_TARGET_LB    = 5;
/** Highest target weight any Voltra I accepts (overdrive firmware). */
constexpr int MAX_TARGET_LB         = 250;
/** Ceiling assumed until the Voltra reports its max-weight setting. */
constexpr int DEFAULT_MAX_TARGET_LB = 230;

/** The weight ceiling a PARAM_MAX_ALLOWED_FORCE reading sets, or -1 if it is not plausible. */
constexpr int max_weight_from_setting(int lb)
{
    return (lb >= MIN_TARGET_LB && lb <= MAX_TARGET_LB) ? lb : -1;
}
constexpr int MIN_CHAINS_LB    = 0;
constexpr int MAX_CHAINS_LB    = 200;
constexpr int MIN_ECCENTRIC_LB = -200;
constexpr int MAX_ECCENTRIC_LB = 200;

// ---------------------------------------------------------------------------
// CRC
// ---------------------------------------------------------------------------
uint8_t  crc8(const uint8_t *data, size_t len);
uint16_t crc16(const uint8_t *data, size_t len);

// ---------------------------------------------------------------------------
// Frame builders. All return the number of bytes written to `out` (0 on error).
// ---------------------------------------------------------------------------
size_t build_frame(uint8_t *out, size_t cap, uint8_t cmd, const uint8_t *payload, size_t payload_len,
                   uint16_t seq, uint8_t sender = APP_SENDER, uint8_t receiver = DEVICE_RECEIVER);

size_t build_param_write(uint8_t *out, size_t cap, uint16_t param, const uint8_t *value, size_t value_len, uint16_t seq);
size_t build_param_write_u8(uint8_t *out, size_t cap, uint16_t param, uint8_t value, uint16_t seq);
size_t build_param_write_u16(uint8_t *out, size_t cap, uint16_t param, uint16_t value, uint16_t seq);
size_t build_param_write_i16(uint8_t *out, size_t cap, uint16_t param, int16_t value, uint16_t seq);
size_t build_param_read(uint8_t *out, size_t cap, const uint16_t *ids, size_t count, uint16_t seq);

/** Vendor frame (CMD_VENDOR) carrying a sub-command and its argument bytes. */
size_t build_vendor(uint8_t *out, size_t cap, const uint8_t *payload, size_t payload_len, uint16_t seq);

/** "App hello" handshake frame (cmd 0x4F from sender 0x01). Must be the first write after connecting. */
size_t build_app_hello(uint8_t *out, size_t cap, const char *app_name);

// Captured bootstrap frames sent (in order) after the app hello.
struct BootFrame {
    const char *label;
    const uint8_t *data;
    size_t len;
};
extern const BootFrame BOOTSTRAP_FRAMES[];
extern const size_t BOOTSTRAP_FRAME_COUNT;

// ---------------------------------------------------------------------------
// Parsing
// ---------------------------------------------------------------------------
struct Packet {
    uint8_t type;
    uint8_t sender;
    uint8_t receiver;
    uint16_t seq;
    uint16_t proto;
    uint8_t cmd;
    const uint8_t *payload;
    size_t payload_len;
    bool crc_ok;
};

/**
 * Total frame length announced by a buffer starting with a header.
 * @return >0 length, 0 if more bytes are needed, -1 if the buffer is not a frame.
 */
int expected_frame_length(const uint8_t *buf, size_t len);

/** Parse a complete frame. Returns false if it is malformed (CRC mismatches only set crc_ok). */
bool parse_packet(const uint8_t *frame, size_t len, Packet &out);

struct ParamValue {
    uint16_t id;
    int32_t value;
};

/** Decode the (id, value) list of a PARAM_READ response or ASYNC_STATE push. */
size_t decode_params(const Packet &pkt, ParamValue *out, size_t max);
/** The list says that no workout mode is open. */
inline bool reports_no_mode(const ParamValue *v, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (v[i].id == PARAM_FITNESS_WORKOUT_STATE) return v[i].value == 0;
    return false;
}

struct RepTelemetry {
    uint8_t set_count;
    uint16_t rep_count;
    uint8_t phase;   // 0 idle, 1 pull, 2 transition, 3 return
    /**
     * Live resistance on the cable in 0.1 lb (payload offset 11, u16 LE), -1 if the frame
     * is too short. Captured: it includes the accessories, e.g. 20 lb with 50% chains
     * reads 20.5 at the bottom of a rep and 30.0 at the top, matching the Voltra's screen.
     */
    int force_tenths_lb;
    int position_mm;   // cable position (offset 13, u16 LE), -1 if the frame is too short
    /**
     * Resistance the Voltra is aiming for at this cable position, 0.1 lb (offset 43, u16 LE),
     * -1 if the frame is too short. In resistance band and isokinetic it is what the Voltra and the
     * app show: 5.0 lb at rest (2.0 kg on screen), in a band rising to its maximum.
     */
    int target_tenths_lb;
    /** Power right now, W (offset 17, u16 LE): force x speed. -1 if the frame is too short. */
    int power_w;
    uint32_t tick_ms;   // the Voltra's clock (offset 27, u32 LE), 0 if the frame is too short
};
bool parse_rep_telemetry(const Packet &pkt, RepTelemetry &out);

/**
 * Peak power of the pull that just ended, W (cmd 0xAA, "82 3B 01 ...", offset 24, u32 LE),
 * or -1 if this is another packet. "82 3B 02" is the same for the way back.
 */
int parse_pull_peak_w(const Packet &pkt);

/**
 * Workout status, pushed by the Voltra (cmd 0xAA, "80 25 MM 00 SS ...") the moment it
 * changes. Captured: 0 unloaded, 1 loading, 2 set in progress / ready for one, 3 resting
 * (about 3.5 s after the last rep), 4 unloading. Unlike the fitness mode, it follows
 * every set, however the Voltra was loaded.
 */
constexpr int WORKOUT_STATUS_UNLOADED  = 0;
constexpr int WORKOUT_STATUS_LOADING   = 1;
constexpr int WORKOUT_STATUS_ACTIVE    = 2;
constexpr int WORKOUT_STATUS_RESTING   = 3;
constexpr int WORKOUT_STATUS_UNLOADING = 4;

/**
 * Whether a load being re-issued must be given up, because the Voltra has let go of the weight
 * itself (auto unload, holding time, its own button): loading again would put it back untouched.
 * `held`: the weight was on at some point since the load was asked for. `reassert`: it was on from
 * the start, and only a setting was written; then a mode of 0 says so as well.
 */
constexpr bool load_lost(bool held, bool reassert, int mode, int status)
{
    return held && (status == WORKOUT_STATUS_UNLOADED || status == WORKOUT_STATUS_UNLOADING ||
                    (reassert && mode >= 0 && (mode & 0xFF) == FITNESS_MODE_UNLOADED));
}

/** Cardio's summary, pushed about 20 times a second once subscribed (PARAM_TELEMETRY_SUBSCRIBE). */
struct CardioTelemetry {
    int strokes_min = 0;
    int pace_tenths = 0;       // of a second per 500 m, 0 before the first stroke
    int avg_pace_tenths = 0;
    int ms = 0;
    int distance_m = 0;
    int goal_m = 0;            // 0 = none
    /** Metres as the Voltra shows them: those left to the goal, else those done. */
    int shown_m() const { return goal_m <= 0 ? distance_m : distance_m >= goal_m ? 0 : goal_m - distance_m; }
};
bool parse_cardio(const Packet &pkt, CardioTelemetry &out);
/** Cardio as its workout status names it: 1 ski, 0 row, -1 another mode or packet. */
int parse_cardio_ski(const Packet &pkt);

/** @return the status byte, or -1 if this is not a workout-status packet */
int parse_workout_status(const Packet &pkt);

/**
 * Cable pulled out since loading, all reps added up, in mm ("84 40", about once a second).
 * Captured: 1850 where the outward moves in the rep telemetry add up to 1850. -1 if absent.
 */
int parse_pulled_mm(const Packet &pkt);

/**
 * Sled pull's distance goal in mm, 0 without one, -1 if not in this frame. It is in the
 * workout status frame, which comes as a pull starts. Captured: 0, 125 (12.5 m), 250 (25 m).
 */
int parse_sled_goal_mm(const Packet &pkt);

/** @return 1 activated, 0 not activated, -1 not an activation packet */
int parse_activation(const Packet &pkt);

/** Reassembles frames that arrive split across (or packed into) BLE notifications. */
class FrameAssembler {
public:
    typedef void (*Sink)(void *ctx, const uint8_t *frame, size_t len);
    void accept(const uint8_t *data, size_t len, Sink sink, void *ctx);
    void clear() { len_ = 0; }

private:
    uint8_t buf_[MAX_FRAME];
    size_t len_ = 0;
};

}  // namespace voltra
