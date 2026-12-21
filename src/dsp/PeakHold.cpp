#include "pa_analyzer/dsp/PeakHold.hpp"

#include <algorithm>

namespace pa::dsp {

void PeakHold::prepare(std::size_t numBins, float floorDb) {
    floorDb_ = floorDb;
    peaks_.assign(numBins, floorDb_);
    holdTimers_.assign(numBins, 0.0f);
}

void PeakHold::reset() noexcept {
    std::fill(peaks_.begin(), peaks_.end(), floorDb_);
    std::fill(holdTimers_.begin(), holdTimers_.end(), 0.0f);
}

void PeakHold::update(const float* currentDb, std::size_t count, float deltaSec) noexcept {
    const std::size_t n = std::min(count, peaks_.size());
    const float dt = std::max(0.0f, deltaSec);
    const float decayStep = decayDbPerSec_ * dt;

    if (mode_ == PeakHoldMode::Infinite) {
        for (std::size_t i = 0; i < n; ++i) {
            if (currentDb[i] > peaks_[i]) {
                peaks_[i] = currentDb[i];
            }
        }
        return;
    }

    for (std::size_t i = 0; i < n; ++i) {
        if (currentDb[i] >= peaks_[i]) {
            peaks_[i] = currentDb[i];
            holdTimers_[i] = holdTimeSec_;
        } else if (holdTimers_[i] > 0.0f) {
            holdTimers_[i] = std::max(0.0f, holdTimers_[i] - dt);
        } else {
            peaks_[i] = std::max(std::max(currentDb[i], floorDb_), peaks_[i] - decayStep);
        }
    }
}

} // namespace pa::dsp
