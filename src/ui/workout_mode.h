#pragma once
/*
 * The Voltra's workout modes and the one setting the knob turns in each. The mode is picked
 * on the Voltra or on the start screen (ui/start_screen.h). No LVGL here, so it is unit-tested on the host.
 *
 * Values are what the Voltra stores: whole pounds, mm/s for isokinetic speed.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>

#include "ui/knob_step.h"
#include "ui/units.h"

namespace workout_mode {

// PARAM_FITNESS_WORKOUT_STATE. 1, 2, 7 and 11 captured; the rest from the Android port.
constexpr int WEIGHT = 1, BAND = 2, ROWING = 3, DAMPER = 4, CUSTOM_CURVE = 6, ISOKINETIC = 7,
              ISOMETRIC = 8, SLED = 11;

/** Weight training, also while no mode is open (loading then enters it) or not known yet. */
constexpr bool is_weight(int state) { return state <= WEIGHT; }

/** The knob knows this mode's setting. */
constexpr bool has_value(int state) { return state == BAND || state == ISOKINETIC || state == DAMPER || state == ISOMETRIC || state == ROWING; }

/** Set in levels, counted from 0: the damper's I to X and cardio's 1 to 10. */
constexpr bool has_levels(int state) { return state == DAMPER || state == ROWING; }

/** While it runs, sled pull shows the distance; at rest its weight, which is set on the Voltra only. */
constexpr bool shows_distance(int state) { return state == SLED; }

/** Started and stopped, where the other modes load and unload. */
constexpr bool is_started(int state) { return state == ROWING || state == SLED; }

/** Name for the button under the weight, on up to two lines. */
inline const char *name(int state)
{
    switch (state) {
        case WEIGHT: return "Weight\nTraining";
        case BAND: return "Resistance\nBand";
        case ROWING: return "Cardio";
        case DAMPER: return "Damper";
        case CUSTOM_CURVE: return "Custom\nCurves";
        case ISOKINETIC: return "Isokinetic";
        case ISOMETRIC: return "Isometric\nTest";
        case SLED: return "Sled\nPull";
        default: return "Other\nMode";
    }
}

/** The mode's icon (font_icons_*, from tools/gen_icons.py) and colour, those of the Beyond+ app. */
struct Look { const char *icon; unsigned colour; };
inline Look look(int state)
{
    switch (state) {
        case BAND: return {"\xEE\x80\x85", 0x41fddb};          // U+E005
        case ISOKINETIC: return {"\xEE\x80\x86", 0xfde82e};    // U+E006
        case SLED: return {"\xEE\x80\x87", 0xfeec1c};          // U+E007
        case DAMPER: return {"\xEE\x80\x88", 0x84fea7};        // U+E008
        case ISOMETRIC: return {"\xEE\x80\x89", 0x7fe8e7};     // U+E009
        case ROWING: return {"\xEE\x80\x8A", 0x25e5cb};        // U+E00A
        default: return {"", 0x1f2937};
    }
}

// Lowest settings on the Voltra, captured in kg: band 5 kg (11 lb),
// speed 0.1 m/s. The highest speed is from the Android port. For the pound modes' ceiling
// the caller passes the Voltra's max-weight setting.
constexpr int SPEED_MIN = 100, SPEED_MAX = 2000, SPEED_STEP = 50;

/** Damper: levels I to X, kept as 0 to 9, each with a factor (all captured in the app). */
constexpr int DAMPER_LEVELS = 10;
inline int damper_index(int level) { return std::max(0, std::min(level, DAMPER_LEVELS - 1)); }
inline int damper_factor(int level)
{
    static const uint8_t f[DAMPER_LEVELS] = {5, 8, 11, 14, 17, 21, 27, 33, 41, 50};
    return f[damper_index(level)];
}
inline const char *damper_numeral(int level)
{
    static const char *const n[DAMPER_LEVELS] = {"I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X"};
    return n[damper_index(level)];
}

/**
 * Sled pull's HYROX presets by the number the Voltra keeps, from 1 (all captured). The weight is that of the
 * sled being simulated, not of the cable.
 */
struct SledPreset { const char *name; int kg; };
constexpr SledPreset SLED_PRESETS[] = {
    {"Men", 103}, {"Men Pro", 153}, {"Women", 78}, {"Women Pro", 103},
    {"Doubles Men", 103}, {"Doubles Women", 78}, {"Doubles Mixed", 103},
    {"Relay Men", 103}, {"Relay Women", 78}, {"Relay Mixed", 103},
};
constexpr int SLED_PRESET_COUNT = sizeof(SLED_PRESETS) / sizeof(SLED_PRESETS[0]);
/** The weight in use, in lb; -1 if not read, or a preset not known here. */
inline int sled_weight(int custom_lb, int preset)
{
    if (preset <= 0) return custom_lb;
    return preset > SLED_PRESET_COUNT ? -1 : (int)(SLED_PRESETS[preset - 1].kg * 2.2046226 + 0.5);
}

/**
 * The distances to choose from in cardio and sled pull, 0.1 m, in the Voltra's order. Sled pull
 * has the custom one set on the Voltra as its last, if that is known.
 */
constexpr int CARDIO_DISTANCES[] = {500, 1000, 5000, 10000, 20000, 50000}, SLED_DISTANCES[] = {125, 250, 500};
constexpr int CARDIO_DISTANCE_COUNT = 6, SLED_DISTANCE_COUNT = 3;
constexpr int distance_count(int state, int custom)
{
    return state == ROWING ? CARDIO_DISTANCE_COUNT : state == SLED ? SLED_DISTANCE_COUNT + (custom > 0) : 0;
}
constexpr int distance(int state, int index, int custom)
{
    return state == ROWING ? CARDIO_DISTANCES[index] : index < SLED_DISTANCE_COUNT ? SLED_DISTANCES[index] : custom;
}

/** Isometric test: the force ranges with their time limits, as captured on the Voltra. */
struct IsometricRange { int lb; uint8_t s; };
constexpr int ISOMETRIC_RANGE_COUNT = 5;
constexpr IsometricRange ISOMETRIC_RANGES[ISOMETRIC_RANGE_COUNT] = {{50, 180}, {100, 90}, {200, 40}, {300, 20}, {400, 15}};
/** The range nearest to a stored value. */
inline int isometric_index(int lb)
{
    int best = 0;
    for (int i = 1; i < ISOMETRIC_RANGE_COUNT; i++)
        if (std::abs(ISOMETRIC_RANGES[i].lb - lb) < std::abs(ISOMETRIC_RANGES[best].lb - lb)) best = i;
    return best;
}
inline int step_isometric(int lb, int steps)
{
    return ISOMETRIC_RANGES[std::max(0, std::min(isometric_index(lb) + steps, ISOMETRIC_RANGE_COUNT - 1))].lb;
}

/** Body weight in 0.1 kg, as stored: 0.5 kg or 1 lb a click, 2.5 kg or 5 lb when spun. */
constexpr int BODY_MIN = 200, BODY_MAX = 2500, BODY_START = 750;
inline int body_lb(int hundred_g) { return (int)(hundred_g / 4.5359237 + 0.5); }
inline int step_body(int hundred_g, int steps, bool coarse, bool kg)
{
    if (hundred_g <= 0) hundred_g = BODY_START;   // never set
    const int next = kg ? knobstep::apply_step(hundred_g, steps, coarse ? 25 : 5)
                        : (int)(knobstep::apply_step(body_lb(hundred_g), steps, coarse ? 5 : 1) * 4.5359237 + 0.5);
    return std::max(BODY_MIN, std::min(next, BODY_MAX));
}

inline int min_value(int state, bool kg)
{
    if (has_levels(state)) return 0;
    if (state == ISOKINETIC) return SPEED_MIN;
    return kg ? 11 : 10;
}
inline int max_value(int state, int max_lb)
{
    return state == ISOKINETIC ? SPEED_MAX : has_levels(state) ? DAMPER_LEVELS - 1 : max_lb;
}

inline int clamp(int state, int v, int max_lb, bool kg)
{
    return std::max(min_value(state, kg), std::min(v, max_value(state, max_lb)));
}

/** Turn the knob: speed 0.05 / 0.1 m/s, one damper level, else as the weight (2.5 / 5 kg or 5 / 10 lb). */
inline int step(int state, int v, int steps, bool coarse, int max_lb, bool kg)
{
    if (state == ISOMETRIC) return step_isometric(v, steps);
    if (has_levels(state)) return clamp(state, v + steps, max_lb, kg);
    const int next = state == ISOKINETIC
                         ? knobstep::apply_step(v, steps, coarse ? 2 * SPEED_STEP : SPEED_STEP)
                         : units::step_lb(v, steps, coarse, kg);
    return clamp(state, next, max_lb, kg);
}

/** The - / + buttons: the smallest step, 0.05 m/s, one level, 0.5 kg or 1 lb. */
inline int nudge(int state, int v, int dir, int max_lb, bool kg)
{
    if (state == ISOMETRIC) return step_isometric(v, dir);
    if (has_levels(state)) return clamp(state, v + dir, max_lb, kg);
    const int next = state == ISOKINETIC ? knobstep::apply_step(v, dir, SPEED_STEP)
                                         : units::to_lb(units::from_lb(v, kg) + dir * (kg ? 5 : 10), kg);
    return clamp(state, next, max_lb, kg);
}

/** Band length, cm: the Voltra's own limits, and the knob's slow and fast steps. */
constexpr int LEN_MIN_CM = 50, LEN_MAX_CM = 260, LEN_STEP_CM = 5, LEN_STEP_FAST_CM = 10;
inline int step_length(int cm, int steps, bool coarse)
{
    return std::max(LEN_MIN_CM, std::min(knobstep::apply_step(cm, steps, coarse ? LEN_STEP_FAST_CM : LEN_STEP_CM), LEN_MAX_CM));
}

/**
 * Isokinetic, the return phase: its speed (0 = auto, then 0.1 to 2.0 m/s) and its loads in
 * lb, 0.5 kg or 1 lb a click and 2.5 kg or 5 lb when spun. The limits are the
 * Voltra's own: 2.0 m/s, 45.0 kg constant and 104.0 kg at most.
 */
constexpr int ISO_LOAD_MIN = 5, ISO_CONST_MAX = 100, ISO_ECC_MAX = 229;
inline int step_return_speed(int v, int steps, bool coarse)
{
    if (v <= 0) {
        if (steps <= 0) return 0;
        v = SPEED_MIN;
        if (--steps == 0) return v;
    }
    const int next = knobstep::apply_step(v, steps, coarse ? 2 * SPEED_STEP : SPEED_STEP);
    return next < SPEED_MIN ? 0 : std::min(next, SPEED_MAX);
}
inline int step_load(int lb, int steps, bool coarse, int max_lb, bool kg)
{
    const int step = kg ? (coarse ? 25 : 5) : (coarse ? 50 : 10);
    const int next = units::to_lb(knobstep::apply_step(units::weight_from_lb(lb, kg), steps, step), kg);
    return std::max(ISO_LOAD_MIN, std::min(next, max_lb));
}

/** These show the resistance right now while loaded. */
constexpr bool shows_live(int state) { return state == BAND || state == ISOKINETIC; }

/** Live resistance of a band or isokinetic (0.1 lb) in tenths of the display unit: 5 lb at rest is 2.0 kg. */
inline int live_x10(int tenths, bool kg)
{
    return kg && tenths <= 52 ? units::MIN_WEIGHT_KG_X10 : units::from_lb_tenths(tenths, kg);
}

/** The same in newtons, for isokinetic's "Force" metric. */
constexpr int newtons(int tenths_lb) { return (int)((int64_t)tenths_lb * 444822 / 1000000.0 + 0.5); }

/** Isometric test: a force (0.1 lb) as the Voltra shows it, in whole newtons, kg or lb. */
inline int isometric_shown(int tenths_lb, bool force, bool kg)
{
    return force ? newtons(tenths_lb) : (int)(tenths_lb * (kg ? 0.045359237 : 0.1) + 0.5);
}
/** A force (0.1 lb) in percent of the body weight, rounded down as on the Voltra; -1 without one. */
inline int percent_of_body(int tenths_lb, int hundred_g)
{
    return hundred_g <= 0 ? -1 : (int)(tenths_lb * 0.045359237 / (hundred_g * 0.1) * 100);
}

/** Minutes and seconds, "4:24"; more than an hour and a half or so stops at 99:59. */
inline void clock(char *out, size_t n, int seconds)
{
    const int s = std::max(0, std::min(seconds, 99 * 60 + 59));
    snprintf(out, n, "%d:%02d", s / 60, s % 60);
}

/** Split for the big number: 550 mm/s -> "0" and ".55", 28 lb in kg -> "12" and ".5". */
inline void split(int state, int v, bool kg, char *whole, size_t wn, char *frac, size_t fn)
{
    if (state == ISOKINETIC) {
        const int c = (v + 5) / 10;
        snprintf(whole, wn, "%d", c / 100);
        snprintf(frac, fn, ".%02d", c % 100);
    } else if (state == DAMPER) {
        snprintf(whole, wn, "%d", damper_factor(v));
        frac[0] = 0;
    } else if (state == ROWING) {
        snprintf(whole, wn, "%d", v + 1);
        frac[0] = 0;
    } else {
        units::split(units::from_lb(v, kg), false, kg, whole, wn, frac, fn);
    }
}

inline const char *unit(int state, bool kg)
{
    return state == ISOKINETIC ? "m/s" : state == DAMPER ? "Factor" : state == ROWING ? "" : units::name(kg);
}

}  // namespace workout_mode
