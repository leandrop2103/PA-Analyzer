#pragma once

#include <string_view>

namespace pa::dsp::filters {

/// Standard acoustic frequency weighting curves (IEC 61672).
/// Default is Z (Zero/Flat). Curves A and C are provided analytically for
/// future SPL-calibrated RTA and octave-band modules.
enum class WeightingCurve {
    Z, ///< Flat (0 dB across entire spectrum)
    A, ///< A-weighting (IEC 61672-1)
    C  ///< C-weighting (IEC 61672-1)
};

[[nodiscard]] std::string_view weightingCurveName(WeightingCurve curve) noexcept;

/// Returns the weighting gain offset in dB at the given frequency (Hz).
[[nodiscard]] float weightingOffsetDb(WeightingCurve curve, double freqHz) noexcept;

} // namespace pa::dsp::filters
