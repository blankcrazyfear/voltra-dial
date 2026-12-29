#pragma once
/*
 * Isometric Test: the time and the peak of one pull, from the force in the rep telemetry (every
 * 100 ms). The Voltra reports no reps or sets there and its workout status stays "active" all the
 * time it is loaded, so the force alone tells when a test runs. Header-only, tested on the host.
 */
#include <stdint.h>

namespace voltra {

class IsometricTest {
public:
    /**
     * Force that counts as pulling, 0.1 lb (21 N). Captured: with it two tests last 8.8 and 7.8 s,
     * and the Voltra's own results say 8.84 and 7.77. The cable at rest reads up to 31 after a test.
     */
    static constexpr int PULL_TENTHS_LB = 47;

    /** One telemetry frame; max_s is the Voltra's time limit, 0 or less if not known. */
    void feed(int force_tenths, uint32_t tick_ms, int max_s)
    {
        if (force_tenths < PULL_TENTHS_LB) {
            active_ = over_ = false;
            return;
        }
        if (over_) return;   // out of time: the next test starts once the cable is let go
        if (!active_) {
            active_ = true;
            start_ = tick_ms;
            peak_ = 0;
        }
        ms_ = (int)(tick_ms - start_);
        if (force_tenths > peak_) peak_ = force_tenths;
        if (max_s > 0 && ms_ >= max_s * 1000) {
            active_ = false;
            over_ = true;
        }
    }
    /** The Voltra unloaded: the result stays. */
    void stop() { active_ = over_ = false; }
    void reset() { *this = IsometricTest(); }

    bool active() const { return active_; }
    int peak_tenths() const { return peak_; }   // of this test or the last one, 0.1 lb
    int ms() const { return ms_; }

private:
    bool active_ = false, over_ = false;
    uint32_t start_ = 0;
    int peak_ = 0, ms_ = 0;
};

}  // namespace voltra
