#pragma once

#include <algorithm>

namespace tramaxe {

// Fixed-step update clock: call tick(renderDt, callback) once per frame.
// Callback runs 0..maxSubsteps times with exactly stepSeconds.
class FixedStepper {
public:
    explicit FixedStepper(double stepSeconds = 1.0/120.0, int maxSubsteps = 8)
        : fixedDt_(stepSeconds), maxSubsteps_(maxSubsteps) {}
    template <class Callback> int tick(double frameDeltaSeconds, Callback&& callback) {
        accumulator_ += std::clamp(frameDeltaSeconds, 0.0, fixedDt_*maxSubsteps_);
        int executed=0;
        while(accumulator_ + 1e-10 >= fixedDt_ && executed < maxSubsteps_) {
            callback(static_cast<float>(fixedDt_));
            accumulator_-=fixedDt_;
            ++executed;
        }
        if(accumulator_ < 0.0) accumulator_=0.0;
        return executed;
    }
    void reset() { accumulator_=0.0; }
    [[nodiscard]] double alpha() const { return std::clamp(accumulator_/fixedDt_,0.0,1.0); }
    [[nodiscard]] double fixedDt() const { return fixedDt_; }
private:
    double fixedDt_;
    double accumulator_ = 0.0;
    int maxSubsteps_;
};

} // namespace tramaxe
