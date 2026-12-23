#pragma once

#include "pa_analyzer/dsp/FFTAnalyzer.hpp"

#include <QColor>
#include <cstddef>
#include <string>
#include <vector>

namespace pa::core {

enum class TargetCurvePreset {
    Off,
    Flat,         ///< Flat reference line
    PaHouseCurve, ///< Gentle LF contour (+3 dB < 100 Hz) and HF roll-off (-2.5 dB/oct > 4 kHz)
    CustomCsv     ///< Loaded from user CSV file
};

struct MeasurementTrace {
    std::string name;
    QColor color{"#00E676"};
    bool visible{true};
    bool isTransferFunction{false};

    std::size_t numBins{0};
    double binWidthHz{11.71875};
    std::vector<float> magnitudeDb;
    std::vector<float> phaseDeg;
    std::vector<float> coherence;
};

/// Manages captured measurement snapshots (Smaart-style Spacebar traces),
/// power-domain Spatial Averaging across visible traces, Target Curves, and CSV import/export.
class TraceManager {
public:
    static constexpr std::size_t kMaxTraces = 12;

    TraceManager() = default;

    /// Captures a snapshot from an RTA/FFT frame.
    void captureRtaTrace(const dsp::SpectrumFrame& frame, const std::string& customName = {});

    /// Captures a snapshot from a Dual-Channel Transfer Function measurement.
    void captureTransferTrace(const float* magDb,
                              const float* phaseDeg,
                              const float* coherence,
                              std::size_t numBins,
                              double binWidthHz,
                              const std::string& customName = {});

    /// Computes true linear-power spatial average of all visible traces of matching mode (`isTf`)
    /// and appends the averaged trace. Returns true if >= 2 compatible traces were averaged.
    bool createSpatialAverage(bool isTransferFunction);

    void clearAll() noexcept { traces_.clear(); }
    void addCustomTrace(MeasurementTrace trace);
    void removeTrace(std::size_t index);
    void toggleTraceVisibility(std::size_t index);

    [[nodiscard]] const std::vector<MeasurementTrace>& traces() const noexcept { return traces_; }
    [[nodiscard]] std::vector<MeasurementTrace>& traces() noexcept { return traces_; }

    // Target Curve
    void setTargetPreset(TargetCurvePreset preset) noexcept { targetPreset_ = preset; }
    [[nodiscard]] TargetCurvePreset targetPreset() const noexcept { return targetPreset_; }
    void setTargetOffsetDb(float offsetDb) noexcept { targetOffsetDb_ = offsetDb; }
    [[nodiscard]] float targetOffsetDb() const noexcept { return targetOffsetDb_; }

    /// Evaluates the active target curve (in dB) at frequency `freqHz`.
    [[nodiscard]] float evaluateTargetDb(double freqHz) const noexcept;
    bool loadCustomTargetCsv(const std::string& filePath);

    // CSV / FRD Export & Import + Full Project (.paproj JSON) Save/Load
    static bool exportRtaCsv(const std::string& filePath, const dsp::SpectrumFrame& frame, float splOffsetDb, bool calibrated);
    static bool exportTraceCsv(const std::string& filePath, const MeasurementTrace& trace);
    static bool exportTraceFrd(const std::string& filePath, const MeasurementTrace& trace);
    bool importTraceCsv(const std::string& filePath);

    bool saveProjectJson(const std::string& filePath) const;
    bool loadProjectJson(const std::string& filePath);

private:
    [[nodiscard]] QColor nextColor() noexcept;

    std::vector<MeasurementTrace> traces_;
    std::size_t nextCounter_{1};

    TargetCurvePreset targetPreset_{TargetCurvePreset::Off};
    float targetOffsetDb_{-20.0f};
    std::vector<std::pair<double, float>> customTargetPoints_;
};

} // namespace pa::core
