#pragma once
#include <stdint.h>

/**
 * Which set and rep count to show between sets. When it is loaded again the Voltra already
 * reports the next set with 0 reps, but its own screen keeps the last one done until the
 * new set starts. No LVGL here, so it is unit-tested on the host.
 */
namespace set_count {

struct Count {
    int set = 0;
    int reps = 0;
};

class LastSet {
public:
    /** Feed every reported pair. */
    void update(int set, int reps)
    {
        now_ = {set, reps};
        if (reps > 0) last_ = now_;
        else if (set < last_.set) last_ = {};   // counting started over: new workout or link
    }

    /** The last set with reps in it; before the first one, what the Voltra reports. */
    Count shown() const { return last_.reps > 0 ? last_ : now_; }

private:
    Count now_, last_;
};

}  // namespace set_count
