#include "pa_analyzer/dsp/filters/WeightingCurves.hpp"

#include <cmath>

namespace pa::dsp::filters {

std::string_view weightingCurveName(WeightingCurve curve) noexcept {
    switch (curve) {
    case WeightingCurve::Z: return "Z (Flat)";
    case WeightingCurve::A: return "A";
    case WeightingCurve::C: return "C";
    }
    return "Z (Flat)";
}

float weightingOffsetDb(WeightingCurve curve, double freqHz) noexcept {
    if (curve == WeightingCurve::Z || freqHz <= 0.0) {
        return 0.0f;
    }

    const double f2 = freqHz * freqHz;
    constexpr double c1 = 20.598997 * 20.598997;
    constexpr double c2 = 107.65265 * 107.65265;
    constexpr double c3 = 737.86223 * 737.86223;
    constexpr double c4 = 12194.217 * 12194.217;

    if (curve == WeightingCurve::C) {
        const double num = c4 * f2;
        const double den = (f2 + c1) * (f2 + c4);
        const double rc = num / den;
        return static_cast<float>(20.0 * std::log10(rc) + 0.0619);
    }

    // Weighting A
    const double num = c4 * f2 * f2;
    const double den = (f2 + c1) * std::sqrt((f2 + c2) * (f2 + c3)) * (f2 + c4);
    const double ra = num / den;
    return static_cast<float>(20.0 * std::log10(ra) + 2.0000);
}

} // namespace pa::dsp::filters
