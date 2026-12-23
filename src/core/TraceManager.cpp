#include "pa_analyzer/core/TraceManager.hpp"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace pa::core {

QColor TraceManager::nextColor() noexcept {
    static const std::array<const char*, 8> kPalette{
        "#00E676", "#FFD740", "#E040FB", "#18FFFF",
        "#FF6E40", "#B2FF59", "#FF4081", "#7C4DFF"
    };
    const char* hex = kPalette[(nextCounter_ - 1) % kPalette.size()];
    return QColor(hex);
}

void TraceManager::captureRtaTrace(const dsp::SpectrumFrame& frame, const std::string& customName) {
    if (frame.numBins < 2 || frame.binWidthHz <= 0.0) return;
    if (traces_.size() >= kMaxTraces) {
        traces_.erase(traces_.begin());
    }

    MeasurementTrace tr;
    tr.color = nextColor();
    tr.name = customName.empty() ? ("Trace #" + std::to_string(nextCounter_)) : customName;
    ++nextCounter_;
    tr.visible = true;
    tr.isTransferFunction = false;
    tr.numBins = frame.numBins;
    tr.binWidthHz = frame.binWidthHz;
    tr.magnitudeDb.assign(frame.currentDb.begin(), frame.currentDb.begin() + static_cast<std::ptrdiff_t>(frame.numBins));
    traces_.push_back(std::move(tr));
}

void TraceManager::captureTransferTrace(const float* magDb,
                                        const float* phaseDeg,
                                        const float* coherence,
                                        std::size_t numBins,
                                        double binWidthHz,
                                        const std::string& customName) {
    if (!magDb || numBins < 2 || binWidthHz <= 0.0) return;
    if (traces_.size() >= kMaxTraces) {
        traces_.erase(traces_.begin());
    }

    MeasurementTrace tr;
    tr.color = nextColor();
    tr.name = customName.empty() ? ("TF #" + std::to_string(nextCounter_)) : customName;
    ++nextCounter_;
    tr.visible = true;
    tr.isTransferFunction = true;
    tr.numBins = numBins;
    tr.binWidthHz = binWidthHz;
    tr.magnitudeDb.assign(magDb, magDb + numBins);
    if (phaseDeg) tr.phaseDeg.assign(phaseDeg, phaseDeg + numBins);
    if (coherence) tr.coherence.assign(coherence, coherence + numBins);
    traces_.push_back(std::move(tr));
}

bool TraceManager::createSpatialAverage(bool isTransferFunction) {
    std::vector<const MeasurementTrace*> matching;
    for (const auto& t : traces_) {
        if (t.visible && t.isTransferFunction == isTransferFunction && t.numBins >= 2) {
            matching.push_back(&t);
        }
    }
    if (matching.size() < 2) {
        return false;
    }

    // Use the first matching trace's frequency grid and interpolate others in linear power
    const MeasurementTrace& ref = *matching.front();
    MeasurementTrace avg;
    avg.color = QColor("#FFFFFF");
    avg.name = (isTransferFunction ? "Média TF (" : "Média Espacial (") + std::to_string(matching.size()) + ")";
    avg.visible = true;
    avg.isTransferFunction = isTransferFunction;
    avg.numBins = ref.numBins;
    avg.binWidthHz = ref.binWidthHz;
    avg.magnitudeDb.resize(ref.numBins, -140.0f);

    auto sampleTraceDb = [](const MeasurementTrace& t, double freqHz) -> float {
        if (t.binWidthHz <= 0.0 || t.numBins < 2) return -140.0f;
        const double idxF = std::clamp(freqHz / t.binWidthHz, 0.0, static_cast<double>(t.numBins - 1));
        const std::size_t i0 = static_cast<std::size_t>(std::floor(idxF));
        const std::size_t i1 = std::min(t.numBins - 1, i0 + 1);
        const double frac = idxF - static_cast<double>(i0);
        return static_cast<float>(t.magnitudeDb[i0] * (1.0 - frac) + t.magnitudeDb[i1] * frac);
    };

    for (std::size_t k = 0; k < ref.numBins; ++k) {
        const double freq = static_cast<double>(k) * ref.binWidthHz;
        double sumPower = 0.0;
        for (const auto* tr : matching) {
            const float db = sampleTraceDb(*tr, freq);
            sumPower += std::pow(10.0, static_cast<double>(db) * 0.1);
        }
        const double meanPower = sumPower / static_cast<double>(matching.size());
        avg.magnitudeDb[k] = static_cast<float>(10.0 * std::log10(std::max(meanPower, 1e-14)));
    }

    if (isTransferFunction && !ref.coherence.empty()) {
        avg.coherence.assign(ref.numBins, 1.0f);
        avg.phaseDeg = ref.phaseDeg;
    }

    if (traces_.size() >= kMaxTraces) {
        traces_.erase(traces_.begin());
    }
    traces_.push_back(std::move(avg));
    return true;
}

void TraceManager::addCustomTrace(MeasurementTrace trace) {
    if (trace.numBins < 2 || trace.binWidthHz <= 0.0) return;
    if (!trace.color.isValid()) {
        trace.color = nextColor();
    }
    if (trace.name.empty()) {
        trace.name = "Math #" + std::to_string(nextCounter_++);
    } else {
        ++nextCounter_;
    }
    if (traces_.size() >= kMaxTraces) {
        traces_.erase(traces_.begin());
    }
    traces_.push_back(std::move(trace));
}

void TraceManager::removeTrace(std::size_t index) {
    if (index < traces_.size()) {
        traces_.erase(traces_.begin() + static_cast<std::ptrdiff_t>(index));
    }
}

void TraceManager::toggleTraceVisibility(std::size_t index) {
    if (index < traces_.size()) {
        traces_[index].visible = !traces_[index].visible;
    }
}

float TraceManager::evaluateTargetDb(double freqHz) const noexcept {
    if (freqHz <= 0.0) return targetOffsetDb_;

    switch (targetPreset_) {
    case TargetCurvePreset::Off:
    case TargetCurvePreset::Flat:
        return targetOffsetDb_;

    case TargetCurvePreset::PaHouseCurve: {
        // Classic live PA contour:
        //   +3.5 dB shelf below 60 Hz ramping smoothly down to 0 dB by 160 Hz,
        //   0 dB flat from 160 Hz to 3.5 kHz,
        //   -2.5 dB/octave gentle roll-off above 3.5 kHz.
        double shape = 0.0;
        if (freqHz < 160.0) {
            const double octBelow = std::log2(160.0 / std::max(25.0, freqHz));
            shape += std::min(4.0, octBelow * 1.45);
        } else if (freqHz > 3500.0) {
            const double octAbove = std::log2(freqHz / 3500.0);
            shape -= octAbove * 2.5;
        }
        return targetOffsetDb_ + static_cast<float>(shape);
    }

    case TargetCurvePreset::CustomCsv: {
        if (customTargetPoints_.empty()) return targetOffsetDb_;
        if (freqHz <= customTargetPoints_.front().first) {
            return targetOffsetDb_ + customTargetPoints_.front().second;
        }
        if (freqHz >= customTargetPoints_.back().first) {
            return targetOffsetDb_ + customTargetPoints_.back().second;
        }
        auto it = std::lower_bound(
            customTargetPoints_.begin(), customTargetPoints_.end(), freqHz,
            [](const auto& p, double f) { return p.first < f; });
        const auto& p1 = *it;
        const auto& p0 = *(it - 1);
        const double t = (std::log10(freqHz) - std::log10(p0.first))
                       / std::max(1e-9, std::log10(p1.first) - std::log10(p0.first));
        return targetOffsetDb_ + static_cast<float>(p0.second * (1.0 - t) + p1.second * t);
    }
    }
    return targetOffsetDb_;
}

bool TraceManager::loadCustomTargetCsv(const std::string& filePath) {
    std::ifstream in(filePath);
    if (!in.is_open()) return false;

    std::vector<std::pair<double, float>> pts;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::replace(line.begin(), line.end(), ';', ',');
        std::stringstream ss(line);
        std::string fStr, dbStr;
        if (!std::getline(ss, fStr, ',') || !std::getline(ss, dbStr, ',')) continue;
        try {
            const double f = std::stod(fStr);
            const float db = std::stof(dbStr);
            if (f > 1.0 && f <= 96000.0) {
                pts.emplace_back(f, db);
            }
        } catch (...) {
            continue;
        }
    }
    if (pts.size() < 2) return false;
    std::sort(pts.begin(), pts.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    customTargetPoints_ = std::move(pts);
    targetPreset_ = TargetCurvePreset::CustomCsv;
    return true;
}

bool TraceManager::exportRtaCsv(const std::string& filePath,
                                const dsp::SpectrumFrame& frame,
                                float splOffsetDb,
                                bool calibrated) {
    if (frame.numBins < 2) return false;
    std::ofstream out(filePath);
    if (!out.is_open()) return false;

    out << std::fixed << std::setprecision(3);
    if (calibrated) {
        out << "Frequency_Hz,Current_dBFS,PeakHold_dBFS,Current_dBSPL\n";
    } else {
        out << "Frequency_Hz,Current_dBFS,PeakHold_dBFS\n";
    }

    for (std::size_t k = 1; k < frame.numBins; ++k) {
        const double f = static_cast<double>(k) * frame.binWidthHz;
        out << f << "," << frame.currentDb[k] << "," << frame.peakHoldDb[k];
        if (calibrated) {
            out << "," << (frame.currentDb[k] + splOffsetDb);
        }
        out << "\n";
    }
    return true;
}

bool TraceManager::exportTraceCsv(const std::string& filePath, const MeasurementTrace& trace) {
    if (trace.numBins < 2) return false;
    std::ofstream out(filePath);
    if (!out.is_open()) return false;

    out << std::fixed << std::setprecision(3);
    if (trace.isTransferFunction) {
        out << "Frequency_Hz,Magnitude_dB,Phase_Deg,Coherence\n";
    } else {
        out << "Frequency_Hz,Magnitude_dBFS\n";
    }

    for (std::size_t k = 1; k < trace.numBins; ++k) {
        const double f = static_cast<double>(k) * trace.binWidthHz;
        out << f << "," << trace.magnitudeDb[k];
        if (trace.isTransferFunction) {
            const float ph = (k < trace.phaseDeg.size()) ? trace.phaseDeg[k] : 0.0f;
            const float coh = (k < trace.coherence.size()) ? trace.coherence[k] : 1.0f;
            out << "," << ph << "," << coh;
        }
        out << "\n";
    }
    return true;
}

bool TraceManager::importTraceCsv(const std::string& filePath) {
    std::ifstream in(filePath);
    if (!in.is_open()) return false;

    std::vector<double> freqs;
    std::vector<float> mags;
    std::vector<float> phases;
    std::vector<float> cohs;

    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::replace(line.begin(), line.end(), ';', ',');
        std::stringstream ss(line);
        std::string c0, c1, c2, c3;
        if (!std::getline(ss, c0, ',') || !std::getline(ss, c1, ',')) continue;
        try {
            const double f = std::stod(c0);
            const float m = std::stof(c1);
            freqs.push_back(f);
            mags.push_back(m);
            if (std::getline(ss, c2, ',') && std::getline(ss, c3, ',')) {
                phases.push_back(std::stof(c2));
                cohs.push_back(std::stof(c3));
            }
        } catch (...) {
            continue;
        }
    }
    if (freqs.size() < 8) return false;

    const double binW = (freqs.back() - freqs.front()) / static_cast<double>(freqs.size() - 1);
    if (binW <= 0.0) return false;

    MeasurementTrace tr;
    tr.color = nextColor();
    tr.name = "CSV #" + std::to_string(nextCounter_++);
    tr.visible = true;
    tr.isTransferFunction = (phases.size() == mags.size() && cohs.size() == mags.size());
    tr.binWidthHz = binW;
    tr.numBins = mags.size() + 1;
    tr.magnitudeDb.reserve(tr.numBins);
    tr.magnitudeDb.push_back(mags.front());
    tr.magnitudeDb.insert(tr.magnitudeDb.end(), mags.begin(), mags.end());
    if (tr.isTransferFunction) {
        tr.phaseDeg.push_back(0.0f);
        tr.phaseDeg.insert(tr.phaseDeg.end(), phases.begin(), phases.end());
        tr.coherence.push_back(1.0f);
        tr.coherence.insert(tr.coherence.end(), cohs.begin(), cohs.end());
    }

    if (traces_.size() >= kMaxTraces) traces_.erase(traces_.begin());
    traces_.push_back(std::move(tr));
    return true;
}

bool TraceManager::exportTraceFrd(const std::string& filePath, const MeasurementTrace& trace) {
    if (trace.numBins < 2 || trace.binWidthHz <= 0.0) return false;
    QFile file(QString::fromUtf8(filePath.data(), static_cast<qsizetype>(filePath.size())));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return false;

    QByteArray out;
    out.reserve(static_cast<qsizetype>(trace.numBins * 32));
    out += "* PA Analyzer Pro FRD Export: " + QByteArray::fromStdString(trace.name) + "\n";
    for (std::size_t k = 1; k < trace.numBins; ++k) {
        const double f = static_cast<double>(k) * trace.binWidthHz;
        const float mag = trace.magnitudeDb[k];
        const float ph = (k < trace.phaseDeg.size()) ? trace.phaseDeg[k] : 0.0f;
        out += QByteArray::number(f, 'f', 3) + " "
             + QByteArray::number(mag, 'f', 3) + " "
             + QByteArray::number(ph, 'f', 3) + "\n";
    }
    file.write(out);
    file.close();
    return file.error() == QFile::NoError;
}

bool TraceManager::saveProjectJson(const std::string& filePath) const {
    QJsonObject root;
    root["format"] = "PAAnalyzerProject";
    root["schemaVersion"] = 1;
    root["targetPreset"] = static_cast<int>(targetPreset_);
    root["targetOffsetDb"] = static_cast<double>(targetOffsetDb_);

    QJsonArray tracesArr;
    for (const auto& t : traces_) {
        QJsonObject obj;
        obj["name"] = QString::fromStdString(t.name);
        obj["color"] = t.color.name();
        obj["visible"] = t.visible;
        obj["isTransferFunction"] = t.isTransferFunction;
        obj["binWidthHz"] = t.binWidthHz;

        QJsonArray magArr;
        for (float v : t.magnitudeDb) magArr.append(static_cast<double>(v));
        obj["magnitudeDb"] = magArr;

        if (!t.phaseDeg.empty()) {
            QJsonArray phArr;
            for (float v : t.phaseDeg) phArr.append(static_cast<double>(v));
            obj["phaseDeg"] = phArr;
        }
        if (!t.coherence.empty()) {
            QJsonArray cohArr;
            for (float v : t.coherence) cohArr.append(static_cast<double>(v));
            obj["coherence"] = cohArr;
        }
        tracesArr.append(obj);
    }
    root["traces"] = tracesArr;

    QFile file(QString::fromUtf8(filePath.data(), static_cast<qsizetype>(filePath.size())));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    file.close();
    return file.error() == QFile::NoError;
}

bool TraceManager::loadProjectJson(const std::string& filePath) {
    QFile file(QString::fromUtf8(filePath.data(), static_cast<qsizetype>(filePath.size())));
    if (!file.open(QIODevice::ReadOnly)) return false;

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) return false;
    const QJsonObject root = doc.object();
    if (root["format"].toString() != "PAAnalyzerProject") return false;

    std::vector<MeasurementTrace> loaded;
    const QJsonArray arr = root["traces"].toArray();
    for (const auto& val : arr) {
        if (!val.isObject()) continue;
        const QJsonObject obj = val.toObject();
        MeasurementTrace tr;
        tr.name = obj["name"].toString().toStdString();
        tr.color = QColor(obj["color"].toString("#00E676"));
        tr.visible = obj["visible"].toBool(true);
        tr.isTransferFunction = obj["isTransferFunction"].toBool(false);
        tr.binWidthHz = obj["binWidthHz"].toDouble(11.71875);

        for (const auto& m : obj["magnitudeDb"].toArray()) {
            tr.magnitudeDb.push_back(static_cast<float>(m.toDouble(-140.0)));
        }
        for (const auto& p : obj["phaseDeg"].toArray()) {
            tr.phaseDeg.push_back(static_cast<float>(p.toDouble(0.0)));
        }
        for (const auto& c : obj["coherence"].toArray()) {
            tr.coherence.push_back(static_cast<float>(c.toDouble(1.0)));
        }
        tr.numBins = tr.magnitudeDb.size();
        if (tr.numBins >= 2 && tr.binWidthHz > 0.0) {
            loaded.push_back(std::move(tr));
        }
    }

    traces_ = std::move(loaded);
    targetPreset_ = static_cast<TargetCurvePreset>(root["targetPreset"].toInt(0));
    targetOffsetDb_ = static_cast<float>(root["targetOffsetDb"].toDouble(-20.0));
    nextCounter_ = traces_.size() + 1;
    return true;
}

} // namespace pa::core
