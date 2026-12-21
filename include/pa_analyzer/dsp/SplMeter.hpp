#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pa::dsp {

enum class SplWeighting {
    A,
    C,
    Z
};

enum class SplTimeConstant {
    Fast, ///< 125 ms (IEC 61672 F)
    Slow  ///< 1000 ms (IEC 61672 S)
};

struct SplSnapshot {
    bool calibrated{false};
    float calibrationOffsetDb{0.0f};

    // Values already include `calibrationOffsetDb` ONLY when `calibrated == true`;
    // otherwise they are strictly in dBFS!
    float fastA{-140.0f};
    float slowA{-140.0f};
    float fastC{-140.0f};
    float slowC{-140.0f};
    float fastZ{-140.0f};
    float slowZ{-140.0f};

    float peakC{-140.0f};
    float peakZ{-140.0f};

    float leqA{-140.0f};
    float leqC{-140.0f};
    float leqZ{-140.0f};
    int leqWindowSeconds{60};
};

/// Real-time IEC 61672 time-domain digital SPL & Leq processor.
/// Never reports uncalibrated values as dB SPL: `calibrated` is explicitly tracked.
class SplMeter {
public:
    static constexpr std::size_t kMaxLeqSeconds = 900; ///< Up to 15-minute rolling Leq

    SplMeter() = default;

    void prepare(double sampleRate);
    void reset() noexcept;

    void setCalibration(bool calibrated, float offsetDb) noexcept {
        calibrated_.store(calibrated, std::memory_order_relaxed);
        offsetDb_.store(offsetDb, std::memory_order_relaxed);
    }
    [[nodiscard]] bool isCalibrated() const noexcept { return calibrated_.load(std::memory_order_relaxed); }
    [[nodiscard]] float calibrationOffsetDb() const noexcept { return offsetDb_.load(std::memory_order_relaxed); }

    void setLeqWindowSeconds(int seconds) noexcept;
    [[nodiscard]] int leqWindowSeconds() const noexcept { return leqWindowSec_.load(std::memory_order_relaxed); }

    /// Processes a block of raw mono float samples ([-1, +1] full-scale). Real-time safe.
    void process(const float* samples, std::size_t count) noexcept;

    /// Returns latest snapshot (thread-safe via atomic snapshot fields).
    [[nodiscard]] SplSnapshot snapshot() const noexcept;

    /// Measured unweighted RMS in dBFS (used by 94 / 114 dB SPL 1 kHz calibration wizard).
    [[nodiscard]] float currentUncalibratedSlowZDb() const noexcept {
        return rawSlowZDb_.load(std::memory_order_relaxed);
    }

private:
    struct Biquad {
        double b0{1.0}, b1{0.0}, b2{0.0};
        double a1{0.0}, a2{0.0};
        double z1{0.0}, z2{0.0};

        void reset() noexcept { z1 = z2 = 0.0; }
        inline double step(double x) noexcept {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    void designWeightingFilters(double fs);

    double sampleRate_{48000.0};

    // 3 cascaded biquads for A-weighting (6 poles), 2 for C-weighting (4 poles)
    std::array<Biquad, 3> aFilter_{};
    std::array<Biquad, 2> cFilter_{};

    // Exponential RMS power states (mean square, so RMS sine of peak 1.0 = -3.01 dBFS;
    // Note: in PA Analyzer dBFS convention where a 1.0 peak sine = 0.0 dBFS, we add +3.0103 dB
    // RMS-to-FS alignment OR keep true RMS dBFS. Standard IEC / AES17 full-scale sine RMS = 0 dBFS AES17
    // adds +3.0103 dB so a 1.0 peak 1 kHz tone reads 0.0 dBFS! Let's use AES17 (+3.0103 dB) for
    // consistency with our 0.00 dBFS sine FFT scale!).
    double fastPowA_{0.0}, slowPowA_{0.0};
    double fastPowC_{0.0}, slowPowC_{0.0};
    double fastPowZ_{0.0}, slowPowZ_{0.0};

    double alphaFast_{0.0};
    double alphaSlow_{0.0};

    // Peak hold with smooth decay (1.5 s hold/decay for readable Peak C / Peak Z)
    double peakHoldLinC_{0.0};
    double peakHoldLinZ_{0.0};
    double peakDecayPerSample_{0.99995};

    // Rolling Leq 1-second energy buckets (zero runtime heap alloc)
    std::vector<double> bucketEnergyA_;
    std::vector<double> bucketEnergyC_;
    std::vector<double> bucketEnergyZ_;
    std::size_t bucketIdx_{0};
    std::size_t validBuckets_{0};
    std::size_t samplesInCurrentSec_{0};
    std::size_t samplesPerSec_{48000};
    double secAccA_{0.0}, secAccC_{0.0}, secAccZ_{0.0};

    std::atomic<bool> calibrated_{false};
    std::atomic<float> offsetDb_{0.0f};
    std::atomic<int> leqWindowSec_{60};

    // Atomic published raw dBFS values (AES17: 1.0 peak sine = 0.00 dBFS)
    std::atomic<float> rawFastADb_{-140.0f};
    std::atomic<float> rawSlowADb_{-140.0f};
    std::atomic<float> rawFastCDb_{-140.0f};
    std::atomic<float> rawSlowCDb_{-140.0f};
    std::atomic<float> rawFastZDb_{-140.0f};
    std::atomic<float> rawSlowZDb_{-140.0f};
    std::atomic<float> rawPeakCDb_{-140.0f};
    std::atomic<float> rawPeakZDb_{-140.0f};
    std::atomic<float> rawLeqADb_{-140.0f};
    std::atomic<float> rawLeqCDb_{-140.0f};
    std::atomic<float> rawLeqZDb_{-140.0f};
};

} // namespace pa::dsp
