#pragma once
/**
 * Cable pulled out since loading, in mm. The Voltra sends its own total about once a second;
 * in between, the cable position it streams ten times a second is added up the same way
 * (outward moves only), so the number on screen does not lag. Unit-tested on the host.
 */
namespace voltra {

class PulledDistance {
public:
    void reset() { *this = PulledDistance(); }

    /** Cable position from the rep telemetry. */
    void position(int mm)
    {
        if (last_ >= 0 && mm > last_) total_ += mm - last_;
        last_ = mm;
    }

    /**
     * The Voltra's total. It can be a little behind: that must not make the number drop. It
     * never goes down within a set, so if it does, a new set began after a rest: carry on.
     */
    void total(int mm)
    {
        if (mm < sent_) before_ += sent_;
        sent_ = mm;
        const int all = before_ + mm;
        if (all > total_ || total_ - all > LAG_MAX_MM) total_ = all;
    }

    int mm() const { return total_; }

private:
    static constexpr int LAG_MAX_MM = 1500;
    int total_ = 0;
    int last_ = -1;
    int sent_ = 0;     // the Voltra's last total
    int before_ = 0;   // earlier sets of the same pull
};

}  // namespace voltra
