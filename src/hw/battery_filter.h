#pragma once
#include <stddef.h>
#include <stdint.h>

/**
 * Turns noisy supply-voltage readings into a steady battery percentage. No hardware
 * access, so it is unit-tested on the host.
 *
 * Measured on the knob: readings of a constant voltage spread over ~170 mV, while the
 * middle of the LiPo curve is 20-25 % per 100 mV. Shown unfiltered, the percentage jumps
 * up and down by several points. On USB the sense pin sees the ~4.8 V supply, not the
 * battery, so the charge is not known then.
 */
namespace battery {

constexpr int UNKNOWN = -2;    // still settling
constexpr int ON_USB = -1;   // on USB power, or no battery

/**
 * Simple piecewise LiPo curve. Full is what the knob reads just off the charger: 4.14 V, and
 * 4.13 V after a night switched off, not the 4.2 V of the textbook.
 */
inline int percent_from_mv(int mv)
{
    struct Pt { int mv; int pct; };
    constexpr Pt curve[] = {
        {4130, 100}, {4100, 94}, {4000, 78}, {3900, 62}, {3800, 45},
        {3700, 25}, {3600, 12}, {3500, 5}, {3300, 0},
    };
    if (mv >= curve[0].mv) return 100;
    for (size_t i = 1; i < sizeof(curve) / sizeof(curve[0]); i++) {
        if (mv >= curve[i].mv) {
            const Pt &a = curve[i - 1];
            const Pt &b = curve[i];
            return b.pct + (mv - b.mv) * (a.pct - b.pct) / (a.mv - b.mv);
        }
    }
    return 0;
}

class Filter {
public:
    /** Feed one reading, about once a second. Returns 0..100, ON_USB or UNKNOWN. */
    int update(int mv)
    {
        // A LiPo never reaches 4.4 V; below 3.0 V there is no battery.
        if (mv > USB_MV || mv < NO_BATTERY_MV) {
            count_ = 0;
            shown_ = UNKNOWN;
            return ON_USB;
        }
        // Plain mean at first, then a running average over about WINDOW readings.
        if (count_ < WINDOW) count_++;
        if (count_ == 1) avg_ = (float)mv;
        else avg_ += ((float)mv - avg_) / (float)count_;
        if (count_ < SETTLE) return UNKNOWN;

        // On battery the charge only goes down. A small rise is noise or the voltage
        // recovering from a load; follow only a clear one.
        const int pct = percent_from_mv((int)(avg_ + 0.5f));
        if (shown_ == UNKNOWN || pct < shown_ || pct >= shown_ + RISE_PCT) shown_ = pct;
        return shown_;
    }

private:
    static constexpr int USB_MV = 4400;
    static constexpr int NO_BATTERY_MV = 3000;
    static constexpr int WINDOW = 60;
    static constexpr int SETTLE = 10;
    static constexpr int RISE_PCT = 8;

    float avg_ = 0;
    int count_ = 0;
    int shown_ = UNKNOWN;
};

}  // namespace battery
