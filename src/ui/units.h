#pragma once
/*
 * Display unit for weights: kilograms or pounds, following the Voltra's own lb/kg
 * setting (PARAM_WEIGHT_UNIT_KG).
 *
 * The Voltra keeps every weight in whole pounds, in kg mode too: it steps 0.5 kg on its
 * screen and stores the nearest pound. Captured: 20.0 kg -> 44 lb, 20.5 -> 45, 21.0 -> 46,
 * 22.5 -> 50. The knob does the same: weights stay in lb internally, and on screen they
 * are rounded to the nearest 0.5 kg, which gives back exactly what the Voltra shows.
 *
 * One 0.5 kg step is 1.1 lb, so every step lands on a different pound value, and since
 * rounding to a pound is off by at most 0.5 lb (0.23 kg), converting that pound value
 * back always gives the same 0.5 kg step again.
 *
 * Display values are carried as tenths of the display unit ("x10"), so 22.5 kg is 225
 * and 45 lb is 450. In kg the decimal is always shown ("20.0"), so the number does not
 * change width as the knob turns. Knob steps, snapping to multiples of the step:
 *   kg: fine 2.5 kg, coarse 5 kg
 *   lb: fine 5 lb,   coarse 10 lb, about the same
 *
 * Header-only and free of Arduino/LVGL dependencies so it can be unit-tested on the host.
 */
#include <stdint.h>
#include <stdio.h>

#include "ui/knob_step.h"

namespace units {

// 1 lb = 0.45359237 kg exactly.
constexpr int64_t KG_PER_LB_E8 = 45359237;
constexpr int64_t E8 = 100000000;

/** Round a / b to the nearest integer, halves away from zero (b > 0). */
inline int64_t div_round(int64_t a, int64_t b)
{
    return a >= 0 ? (a + b / 2) / b : -((-a + b / 2) / b);
}

inline const char *name(bool kg) { return kg ? "kg" : "lb"; }

/** Fine and coarse knob steps, in tenths of the display unit. */
inline int fine_x10(bool kg) { return kg ? 25 : 50; }
inline int coarse_x10(bool kg) { return kg ? 50 : 100; }

/** Whole pounds to tenths of the display unit: kg rounded to the nearest 0.5. */
inline int from_lb(int lb, bool kg)
{
    if (!kg) return lb * 10;
    const int64_t half_kg = div_round((int64_t)lb * KG_PER_LB_E8 * 2, E8);
    return (int)(half_kg * 5);
}

/** Tenths of a pound (live resistance) to tenths of the display unit, same rounding. */
inline int from_lb_tenths(int tenths, bool kg)
{
    if (!kg) return (int)div_round(tenths, 10) * 10;
    const int64_t half_kg = div_round((int64_t)tenths * KG_PER_LB_E8 * 2, E8 * 10);
    return (int)(half_kg * 5);
}

/** Tenths of the display unit back to the nearest whole pound. */
inline int to_lb(int x10, bool kg)
{
    if (!kg) return (int)div_round(x10, 10);
    return (int)div_round((int64_t)x10 * E8, KG_PER_LB_E8 * 10);
}

/**
 * The base weight's display value. Like from_lb(), except at the Voltra's 5 lb minimum:
 * the Voltra's lowest kg setting is 2.0 kg, which it stores as those 5 lb, and it shows
 * them as 2.0 kg. Captured, set on the Voltra in kg: 3.0 kg -> 7 lb, 2.5 -> 6, the lowest
 * (2.0) -> 5. Plain rounding would show 5 lb as 2.5 kg, the same as 6 lb.
 */
constexpr int MIN_WEIGHT_LB = 5;
constexpr int MIN_WEIGHT_KG_X10 = 20;
inline int weight_from_lb(int lb, bool kg)
{
    if (kg && lb == MIN_WEIGHT_LB) return MIN_WEIGHT_KG_X10;
    return from_lb(lb, kg);
}

/**
 * Move a pound value by `detents` knob steps, fine or coarse, in the display unit.
 * Coarse steps snap onto multiples of the coarse step, as knobstep::apply_step does.
 * @return the new value in pounds
 */
inline int step_lb(int lb, int detents, bool coarse, bool kg)
{
    const int step = coarse ? coarse_x10(kg) : fine_x10(kg);
    // apply_step treats a step of 1 as a plain add; ours are always > 1, so they snap
    // onto the step's grid (a weight set on the Voltra between grid points moves to the
    // next one in the direction of travel).
    return to_lb(knobstep::apply_step(from_lb(lb, kg), detents, step), kg);
}

/** As step_lb(), for the base weight: from the 5 lb minimum (2.0 kg) up is 2.5 kg = 6 lb. */
inline int step_weight_lb(int lb, int detents, bool coarse, bool kg)
{
    const int step = coarse ? coarse_x10(kg) : fine_x10(kg);
    return to_lb(knobstep::apply_step(weight_from_lb(lb, kg), detents, step), kg);
}

/**
 * Split a value (tenths) into its whole part and its decimal part for display:
 * 225 -> "22" and ".5". With `decimal` (kg) the decimal is always there, 200 -> "20" and
 * ".0"; without it (lb, percent) it is empty. The decimal separator is a point, as on the Voltra.
 * With `with_sign`, the whole part carries + or - (also for -0.5: "-0" and ".5").
 */
inline void split(int x10, bool with_sign, bool decimal, char *whole, size_t wn, char *frac, size_t fn)
{
    const bool neg = x10 < 0;
    const int a = neg ? -x10 : x10;
    const char *sign = neg ? "-" : (with_sign ? "+" : "");
    snprintf(whole, wn, "%s%d", sign, a / 10);
    if (decimal || a % 10) snprintf(frac, fn, ".%d", a % 10);
    else if (fn) frac[0] = '\0';
}

/** One string, e.g. "22.5", "+2.5", "20.0" (decimal), "45". */
inline void format(char *buf, size_t n, int x10, bool with_sign, bool decimal)
{
    char w[12], f[4];
    split(x10, with_sign, decimal, w, sizeof(w), f, sizeof(f));
    snprintf(buf, n, "%s%s", w, f);
}

}  // namespace units
