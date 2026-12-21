#pragma once

#include <complex>
#include <cstddef>

namespace pa::dsp {

/// Abstract interface for real-to-complex forward and complex-to-real inverse FFT backends.
class IFFTEngine {
public:
    virtual ~IFFTEngine() = default;

    /// Prepares internal plans/buffers for a transform of length `fftSize` (power of 2).
    virtual void prepare(std::size_t fftSize) = 0;

    /// Returns the currently prepared FFT size.
    [[nodiscard]] virtual std::size_t fftSize() const noexcept = 0;

    /// Executes a real-to-complex forward FFT.
    /// `input` must contain `fftSize()` real samples.
    /// `output` must have capacity for `fftSize() / 2 + 1` complex bins.
    virtual void forward(const float* input, std::complex<float>* output) noexcept = 0;

    /// Executes a Hermitian complex-to-real inverse FFT (1/N normalized).
    /// `halfSpectrum` must contain `fftSize() / 2 + 1` complex bins (DC .. Nyquist).
    /// `realOutput` must have capacity for `fftSize()` real samples.
    virtual void inverse(const std::complex<float>* halfSpectrum, float* realOutput) noexcept = 0;
};

} // namespace pa::dsp
