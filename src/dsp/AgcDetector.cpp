#include "pa_analyzer/dsp/AgcDetector.hpp"

#include <algorithm>

namespace pa::dsp {

void AgcDetector::reset() noexcept {
    elapsedSec_ = 0.0f;
    history_.clear();
    suspected_ = false;
    detectedDropDb_ = 0.0f;
    latchTimerSec_ = 0.0f;
}

bool AgcDetector::update(float rmsDbfs, float deltaSec) noexcept {
    const float dt = std::clamp(deltaSec, 0.001f, 0.5f);
    elapsedSec_ += dt;

    history_.push_back({elapsedSec_, rmsDbfs});
    // Keep last 3.2 seconds of RMS history
    while (!history_.empty() && (elapsedSec_ - history_.front().timeSec) > 3.2f) {
        history_.pop_front();
    }

    if (latchTimerSec_ > 0.0f) {
        latchTimerSec_ = std::max(0.0f, latchTimerSec_ - dt);
        if (latchTimerSec_ <= 0.0f) {
            suspected_ = false;
            detectedDropDb_ = 0.0f;
        }
    }

    // Need at least 1.4 seconds of history to evaluate gradual attenuation
    if (history_.size() < 10 || (elapsedSec_ - history_.front().timeSec) < 1.4f) {
        return suspected_;
    }

    // Early window mean (1.4s .. 3.2s ago) vs recent window mean (last 0.4s)
    double earlySum = 0.0;
    int earlyCount = 0;
    double lateSum = 0.0;
    int lateCount = 0;

    for (const auto& s : history_) {
        const float age = elapsedSec_ - s.timeSec;
        if (age >= 1.2f && age <= 3.0f) {
            earlySum += s.rmsDb;
            ++earlyCount;
        } else if (age <= 0.45f) {
            lateSum += s.rmsDb;
            ++lateCount;
        }
    }

    if (earlyCount < 4 || lateCount < 3) {
        return suspected_;
    }

    const float earlyDb = static_cast<float>(earlySum / earlyCount);
    const float lateDb = static_cast<float>(lateSum / lateCount);
    const float dropDb = earlyDb - lateDb;

    // Trigger when a steady signal (>= -45 dBFS) gradually drops by >= 6.0 dB
    // while NOT going completely silent (>= -78 dBFS)
    if (earlyDb >= -45.0f && lateDb >= -78.0f && dropDb >= 6.0f) {
        suspected_ = true;
        detectedDropDb_ = dropDb;
        latchTimerSec_ = 6.0f; // Keep warning visible for 6 seconds so user notices
    }

    return suspected_;
}

} // namespace pa::dsp
