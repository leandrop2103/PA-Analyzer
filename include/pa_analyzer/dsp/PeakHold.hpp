#pragma once

#include <cstddef>
#include <vector>

namespace pa::dsp {

enum class PeakHoldMode {
    Infinite,   ///< Keeps absolute maximum until manually cleared
    Decay       ///< Holds peak for `holdTimeSec`, then decays at `decayDbPerSec`
};

/// Real-time per-bin Peak Hold processor with zero allocations after prepare().
class PeakHold {
public:
    PeakHold() = default;

    void prepare(std::size_t numBins, float floorDb = -140.0f);
    void reset() noexcept;

    void setMode(PeakHoldMode mode) noexcept { mode_ = mode; }
    [[nodiscard]] PeakHoldMode mode() const noexcept { return mode_; }

    void setHoldTimeSeconds(float seconds) noexcept { holdTimeSec_ = seconds < 0.0f ? 0.0f : seconds; }
    [[nodiscard]] float holdTimeSeconds() const noexcept { return holdTimeSec_; }

    void setDecayDbPerSec(float dbPerSec) noexcept { decayDbPerSec_ = dbPerSec < 0.0f ? 0.0f : dbPerSec; }
    [[nodiscard]] float decayDbPerSec() const noexcept { return decayDbPerSec_; }

    void setFloorDb(float floorDb) noexcept { floorDb_ = floorDb; }

    /// Updates peak hold bins with the latest current spectrum in dBFS.
    /// `deltaSec` is elapsed time since the previous update.
    void update(const float* currentDb, std::size_t count, float deltaSec) noexcept;

    [[nodiscard]] const std::vector<float>& values() const noexcept { return peaks_; }
    [[nodiscard]] std::size_t size() const noexcept { return peaks_.size(); }

private:
    PeakHoldMode mode_{PeakHoldMode::Infinite};
    float holdTimeSec_{2.0f};
    float decayDbPerSec_{6.0f};
    float floorDb_{-140.0f};

    std::vector<float> peaks_;
    std::vector<float> holdTimers_;
};

} // namespace pa::dsp
