#include "pa_analyzer/dsp/BuiltInFFTEngine.hpp"

#include <bit>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace pa::dsp {

void BuiltInFFTEngine::prepare(std::size_t fftSize) {
    if (fftSize < 16 || !std::has_single_bit(fftSize)) {
        throw std::invalid_argument("FFT size must be a power of 2 and >= 16");
    }

    fftSize_ = fftSize;
    const std::size_t logN = static_cast<std::size_t>(std::countr_zero(fftSize_));

    bitRev_.resize(fftSize_);
    for (std::size_t i = 0; i < fftSize_; ++i) {
        std::size_t x = i;
        std::size_t r = 0;
        for (std::size_t b = 0; b < logN; ++b) {
            r = (r << 1) | (x & 1u);
            x >>= 1;
        }
        bitRev_[i] = r;
    }

    twiddles_.resize(fftSize_ / 2);
    constexpr double kTwoPi = 2.0 * std::numbers::pi_v<double>;
    for (std::size_t k = 0; k < fftSize_ / 2; ++k) {
        const double angle = -kTwoPi * static_cast<double>(k) / static_cast<double>(fftSize_);
        twiddles_[k] = std::complex<float>(
            static_cast<float>(std::cos(angle)),
            static_cast<float>(std::sin(angle)));
    }

    work_.assign(fftSize_, std::complex<float>(0.0f, 0.0f));
    fullSpecScratch_.assign(fftSize_, std::complex<float>(0.0f, 0.0f));
}

void BuiltInFFTEngine::executeInPlace(bool inverseTransform) noexcept {
    const std::size_t n = fftSize_;
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const std::size_t half = len >> 1;
        const std::size_t step = n / len;
        for (std::size_t i = 0; i < n; i += len) {
            std::size_t twIdx = 0;
            for (std::size_t j = 0; j < half; ++j) {
                const std::complex<float> tw = inverseTransform
                    ? std::conj(twiddles_[twIdx])
                    : twiddles_[twIdx];
                const std::complex<float> u = work_[i + j];
                const std::complex<float> v = work_[i + j + half] * tw;
                work_[i + j] = u + v;
                work_[i + j + half] = u - v;
                twIdx += step;
            }
        }
    }
}

void BuiltInFFTEngine::forward(const float* input, std::complex<float>* output) noexcept {
    if (fftSize_ == 0 || input == nullptr || output == nullptr) {
        return;
    }

    const std::size_t n = fftSize_;
    for (std::size_t i = 0; i < n; ++i) {
        work_[bitRev_[i]] = std::complex<float>(input[i], 0.0f);
    }

    executeInPlace(false);

    const std::size_t bins = n / 2 + 1;
    for (std::size_t k = 0; k < bins; ++k) {
        output[k] = work_[k];
    }
}

void BuiltInFFTEngine::inverse(const std::complex<float>* halfSpectrum, float* realOutput) noexcept {
    if (fftSize_ == 0 || halfSpectrum == nullptr || realOutput == nullptr) {
        return;
    }

    const std::size_t n = fftSize_;
    const std::size_t half = n / 2;

    // Reconstruct full Hermitian-symmetric spectrum: X[N - k] = conj(X[k])
    fullSpecScratch_[0] = std::complex<float>(halfSpectrum[0].real(), 0.0f);
    fullSpecScratch_[half] = std::complex<float>(halfSpectrum[half].real(), 0.0f);
    for (std::size_t k = 1; k < half; ++k) {
        fullSpecScratch_[k] = halfSpectrum[k];
        fullSpecScratch_[n - k] = std::conj(halfSpectrum[k]);
    }

    for (std::size_t i = 0; i < n; ++i) {
        work_[bitRev_[i]] = fullSpecScratch_[i];
    }

    executeInPlace(true);

    const float invN = 1.0f / static_cast<float>(n);
    for (std::size_t i = 0; i < n; ++i) {
        realOutput[i] = work_[i].real() * invN;
    }
}

} // namespace pa::dsp
