#include "pa_analyzer/dsp/WindowFunctions.hpp"

#include <cmath>
#include <numbers>

namespace pa::dsp {

std::string_view windowTypeName(WindowType type) noexcept {
    switch (type) {
    case WindowType::Hann:           return "Hann";
    case WindowType::Hamming:        return "Hamming";
    case WindowType::BlackmanHarris: return "Blackman-Harris";
    case WindowType::Rectangular:    return "Retangular";
    }
    return "Hann";
}

WindowData generateWindow(WindowType type, std::size_t size) {
    WindowData data;
    data.type = type;
    data.coefficients.resize(size, 1.0f);

    if (size == 0) {
        data.coherentGain = 1.0;
        data.enbwBins = 1.0;
        return data;
    }

    constexpr double kTwoPi = 2.0 * std::numbers::pi_v<double>;
    const double nInv = 1.0 / static_cast<double>(size);

    double sum = 0.0;
    double sumSq = 0.0;

    for (std::size_t i = 0; i < size; ++i) {
        const double x = kTwoPi * static_cast<double>(i) * nInv;
        double w = 1.0;

        switch (type) {
        case WindowType::Rectangular:
            w = 1.0;
            break;
        case WindowType::Hann:
            w = 0.5 - 0.5 * std::cos(x);
            break;
        case WindowType::Hamming:
            w = 0.54 - 0.46 * std::cos(x);
            break;
        case WindowType::BlackmanHarris:
            // 4-term Blackman-Harris (-92 dB sidelobes)
            w = 0.35875
              - 0.48829 * std::cos(x)
              + 0.14128 * std::cos(2.0 * x)
              - 0.01168 * std::cos(3.0 * x);
            break;
        }

        data.coefficients[i] = static_cast<float>(w);
        sum += w;
        sumSq += w * w;
    }

    data.coherentGain = sum / static_cast<double>(size);
    data.enbwBins = (static_cast<double>(size) * sumSq) / (sum * sum);
    return data;
}

} // namespace pa::dsp
