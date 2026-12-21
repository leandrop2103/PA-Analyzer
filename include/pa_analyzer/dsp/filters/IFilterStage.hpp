#pragma once

#include <cstddef>

namespace pa::dsp::filters {

/// Modular time-domain filter stage interface.
/// Enables future HPF/LPF measurement filters and cascade biquads (SOS)
/// without modifying the FFT analyzer or audio capture thread.
class IFilterStage {
public:
    virtual ~IFilterStage() = default;

    virtual void prepare(double sampleRate) = 0;
    virtual void reset() noexcept = 0;
    virtual void process(float* samples, std::size_t count) noexcept = 0;
    [[nodiscard]] virtual bool isBypassed() const noexcept = 0;
};

} // namespace pa::dsp::filters
