#pragma once

#include "pa_analyzer/dsp/IFFTEngine.hpp"

#include <complex>
#include <cstddef>
#include <vector>

namespace pa::dsp {

/// High-performance iterative radix-2 Cooley-Tukey forward & inverse FFT engine
/// with precomputed bit-reversal table and twiddle factors. Zero allocations during runtime.
class BuiltInFFTEngine final : public IFFTEngine {
public:
    BuiltInFFTEngine() = default;

    void prepare(std::size_t fftSize) override;
    [[nodiscard]] std::size_t fftSize() const noexcept override { return fftSize_; }
    void forward(const float* input, std::complex<float>* output) noexcept override;
    void inverse(const std::complex<float>* halfSpectrum, float* realOutput) noexcept override;

private:
    void executeInPlace(bool inverseTransform) noexcept;

    std::size_t fftSize_{0};
    std::vector<std::size_t> bitRev_;
    std::vector<std::complex<float>> twiddles_;
    std::vector<std::complex<float>> work_;
    std::vector<std::complex<float>> fullSpecScratch_;
};

} // namespace pa::dsp
