#pragma once
#include <stdint.h>

/**
 * What an accessory (chains, inverse, mountain, eccentric) set to a percentage really adds.
 *
 * Captured on the Voltra: base weight plus accessory never exceeds its max-weight setting.
 * With 25 % set and a 229 lb maximum it applied 46 lb at 182 lb, 42 at 187, 31 at 198, 9 at
 * 220 and 0 at 229, and showed 22 %, 15 % and 4 % on its screen while the percent register
 * still said 25. Host-tested, no LVGL here.
 */
namespace mode_amount {

/** Room left under the maximum, in lb. */
inline int room_lb(int base, int max) { return max > base ? max - base : 0; }

/** `pct` of the base in lb, to the nearest pound as the Voltra does. */
inline int nominal_lb(int base, int pct)
{
    const int x = base * pct;
    return (x >= 0 ? x + 50 : x - 50) / 100;
}

/**
 * What an accessory of `lb` gets when the room under the maximum is `room`. Eccentric can be
 * on together with a chain style (`other_lb`); if both do not fit they share the room in
 * proportion (captured for equal ones: 25 % each at 183 lb gave 23 + 23). A negative
 * eccentric takes weight off: it is never limited and leaves the other one alone.
 */
inline int fit_lb(int lb, int other_lb, int room)
{
    if (lb <= 0) return lb;
    const int sum = lb + (other_lb > 0 ? other_lb : 0);
    return sum <= room ? lb : room * lb / sum;
}

/** Pounds really applied for `pct` of the base, next to another accessory of `other_pct`. */
inline int applied_lb(int base, int max, int pct, int other_pct = 0)
{
    return fit_lb(nominal_lb(base, pct), nominal_lb(base, other_pct), room_lb(base, max));
}

/** One turn of a signed amount, never landing on 0, which would switch the mode off. */
inline int turned(int from, int to, int limit)
{
    if (to == 0) to = to > from ? 1 : -1;
    return to > limit ? limit : to < -limit ? -limit : to;
}

/** `lb` as a percentage of the base, 1 to 100. */
inline int pct_of(int lb, int base)
{
    const int pct = base > 0 ? (lb * 100 + base / 2) / base : 100;
    return pct < 1 ? 1 : pct > 100 ? 100 : pct;
}

/** The percentage the Voltra shows: the set one, or what fits, rounded down. */
inline int shown_pct(int base, int max, int pct, int other_pct = 0)
{
    const int lb = applied_lb(base, max, pct, other_pct);
    if (base <= 0 || lb == nominal_lb(base, pct)) return pct;
    return lb * 100 / base;
}

/**
 * Keeps a mode at its full percentage although a smaller one was written at a heavy weight.
 *
 * Written while it does not fit, a percentage is cut by the Voltra and stored like that
 * (captured: 25 at 198 lb became 15, at 229 lb 0). With two modes the last one written
 * takes all it can and the other is cut to the rest (15 and 0.5). So the knob writes each
 * its share instead, and this remembers that the full amount is wanted, so that it
 * can be written again once the weight comes down.
 */
class Keeper {
public:
    static constexpr uint32_t SETTLE_MS = 4000;   // the percent registers are polled every 3 s

    /** `sent` was just written where `full` is wanted. */
    void wrote(int full, int sent, uint32_t now_ms)
    {
        full_ = full;
        sent_ = sent;
        at_ms_ = now_ms;
        active_ = sent < full;
    }

    void clear() { active_ = false; }
    bool active() const { return active_; }

    /**
     * A percentage reported by the Voltra -> the one the knob goes by: the full one while
     * the report is just what was sent. Any other was set on the Voltra itself and wins.
     */
    int adopt(int reported, uint32_t now_ms)
    {
        if (!active_) return reported;
        if (reported == full_ || reported == sent_ || now_ms - at_ms_ < SETTLE_MS) return full_;
        active_ = false;
        return reported;
    }

private:
    bool active_ = false;
    int full_ = 0;
    int sent_ = 0;
    uint32_t at_ms_ = 0;
};

}  // namespace mode_amount
