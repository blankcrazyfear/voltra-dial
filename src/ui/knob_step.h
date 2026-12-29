#pragma once
/*
 * Knob stepping maths: how far one detent moves a value, based on how fast the
 * knob is being turned.
 *
 * A deliberate, slow turn moves one unit per detent; spinning the knob moves five. The
 * weight goes by the same fine / coarse, with steps of its own (ui/units.h).
 *
 * Header-only and free of Arduino/LVGL dependencies so it can be unit-tested on
 * the host.
 */
#include <stdint.h>

namespace knobstep {

constexpr int STEP_FINE_LB = 1;
constexpr int STEP_COARSE_LB = 5;

/** Per-detent interval thresholds, with a dead band so the mode cannot flap mid-turn. */
constexpr uint32_t COARSE_ENTER_MS = 70;   // faster than this -> coarse
constexpr uint32_t COARSE_EXIT_MS = 140;   // slower than this -> fine
constexpr uint32_t IDLE_RESET_MS = 400;    // a pause this long resets to fine

/** Division rounding towards negative / positive infinity (C truncates towards zero). */
inline int floor_div(int a, int b)
{
    int q = a / b, r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) q--;
    return q;
}

inline int ceil_div(int a, int b)
{
    int q = a / b, r = a % b;
    if (r != 0 && ((r < 0) == (b < 0))) q++;
    return q;
}

/**
 * Move `value` by `detents` steps of `step`.
 *
 * Coarse steps snap onto multiples of `step` in the direction of travel, so speeding
 * up from 47 lb lands on 50 rather than 52 and the number on screen stays round.
 * Fine steps (step <= 1) are a plain add, so exact values are reachable.
 */
inline int apply_step(int value, int detents, int step)
{
    if (step <= 1) return value + detents;
    int base = (detents > 0) ? floor_div(value, step) : ceil_div(value, step);
    return (base + detents) * step;
}

/** Tracks knob turn rate and reports the step size to use for each batch of detents. */
class RateTracker {
public:
    /**
     * @param detents signed detent count seen since the last call (must not be 0)
     * @param now_ms  current millisecond clock
     * @return step size in lb for this batch
     */
    int step(int detents, uint32_t now_ms)
    {
        const int n = detents < 0 ? -detents : detents;
        const uint32_t elapsed = now_ms - last_ms_;
        if (!started_ || elapsed >= IDLE_RESET_MS) {
            // First movement after a pause is always fine, so a single deliberate
            // click is 1 lb no matter how fast the previous turn was.
            coarse_ = false;
        } else if (n > 0) {
            const uint32_t per_detent = elapsed / (uint32_t)n;
            if (per_detent <= COARSE_ENTER_MS) coarse_ = true;
            else if (per_detent >= COARSE_EXIT_MS) coarse_ = false;
        }
        last_ms_ = now_ms;
        started_ = true;
        return coarse_ ? STEP_COARSE_LB : STEP_FINE_LB;
    }

    bool coarse() const { return coarse_; }

    void reset()
    {
        coarse_ = false;
        started_ = false;
        last_ms_ = 0;
    }

private:
    bool coarse_ = false;
    bool started_ = false;
    uint32_t last_ms_ = 0;
};

/** How many clicks of the dial a step takes, chosen in the knob's settings and stored as is. */
enum class Clicks : uint8_t {
    Every,       // each one is a step
    Second,      // every second one
    TwoThenEach, // the second one starts, then each one, until a pause or a change of direction
};
constexpr int CLICKS_COUNT = 3;

/**
 * Makes the weight harder to change by accident: unless every click counts, a single stray
 * one does nothing. A pause or a change of direction starts the count again.
 */
class DetentGate {
public:
    static constexpr int DETENTS_PER_STEP = 2;
    static constexpr uint32_t FORGET_MS = 1000;

    void set(Clicks clicks)
    {
        clicks_ = clicks;
        dir_ = 0;   // start again
    }

    /** @return whole steps to move, signed; 0 while still counting. */
    int feed(int detents, uint32_t now_ms)
    {
        if (detents == 0) return 0;
        const int dir = detents > 0 ? 1 : -1;
        if (now_ms - last_ms_ >= FORGET_MS || dir != dir_) {
            count_ = 0;
            going_ = false;
        }
        dir_ = dir;
        last_ms_ = now_ms;
        if (clicks_ == Clicks::Every || going_) return detents;
        count_ += detents;
        if (clicks_ == Clicks::TwoThenEach) {
            if (count_ * dir < DETENTS_PER_STEP) return 0;
            going_ = true;
            return count_ - dir * (DETENTS_PER_STEP - 1);   // the rest of a fast batch counts too
        }
        const int steps = count_ / DETENTS_PER_STEP;
        count_ -= steps * DETENTS_PER_STEP;
        return steps;
    }

private:
    Clicks clicks_ = Clicks::Second;
    int count_ = 0;
    int dir_ = 0;
    bool going_ = false;
    uint32_t last_ms_ = 0;
};

}  // namespace knobstep
