#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace pa::dsp {

enum class WindowType {
    Hann,
    Hamming,
    BlackmanHarris,
    Rectangular
};

struct WindowData {
    WindowType type{WindowType::Hann};
    std::vector<float> coefficients;
    double coherentGain{1.0};   ///< sum(w[n]) / N — used for exact dBFS sine calibration
    double enbwBins{1.0};       ///< Equivalent Noise Bandwidth in bins
};

[[nodiscard]] std::string_view windowTypeName(WindowType type) noexcept;

/// Generates symmetric/periodic analysis window coefficients suited for FFT.
/// Uses the periodic (DFT-even) formulation w[n] with denominator N so tones
/// centered on a bin have zero phase discontinuity across wrap-around.
[[nodiscard]] WindowData generateWindow(WindowType type, std::size_t size);

} // namespace pa::dsp
