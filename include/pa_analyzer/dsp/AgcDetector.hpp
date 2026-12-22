#pragma once

#include <atomic>
#include <deque>
#include <vector>

namespace pa::dsp {

/// Detects automatic gain control (AGC) or voice noise-suppression clamping.
/// Classic Windows/webcam signature when fed steady Pink Noise:
///   - Signal starts steady and strong (peak recent window >= -45 dBFS)
///   - Within 1.0 to 3.0 seconds, RMS drops by >= 6.0 dB while remaining above
///     a continuous signal floor (>= -78 dBFS) rather than falling to silence.
class AgcDetector {
public:
    AgcDetector() = default;

    void reset() noexcept;

    /// Feeds one RMS measurement (dBFS) with elapsed time `deltaSec`.
    /// Returns true while AGC / Noise-Suppression clamping is suspected.
    bool update(float rmsDbfs, float deltaSec) noexcept;

    [[nodiscard]] bool isSuspected() const noexcept { return suspected_; }
    [[nodiscard]] float detectedDropDb() const noexcept { return detectedDropDb_; }

private:
    struct Sample {
        float timeSec{0.0f};
        float rmsDb{-140.0f};
    };

    float elapsedSec_{0.0f};
    std::deque<Sample> history_;
    bool suspected_{false};
    float detectedDropDb_{0.0f};
    float latchTimerSec_{0.0f};
};

} // namespace pa::dsp
