#pragma once

#include "pa_analyzer/core/Configuration.hpp"

#include <QDialog>

class QComboBox;
class QDoubleSpinBox;

namespace pa::ui {

class SettingsDialog final : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(const core::AppConfiguration& current,
                            const std::vector<std::uint32_t>& availableSampleRates,
                            QWidget* parent = nullptr);

    [[nodiscard]] core::AppConfiguration resultConfiguration() const { return config_; }

private:
    void applyChanges();

    core::AppConfiguration config_;

    QComboBox* cbSampleRate_{nullptr};
    QComboBox* cbWasapiMode_{nullptr};
    QComboBox* cbChannelMode_{nullptr};
    QComboBox* cbRefSource_{nullptr};

    QComboBox* cbFftSize_{nullptr};
    QComboBox* cbWindowType_{nullptr};
    QDoubleSpinBox* spAvgMs_{nullptr};
    QDoubleSpinBox* spVisualGainDb_{nullptr};

    QDoubleSpinBox* spTfAvgMs_{nullptr};
    QDoubleSpinBox* spCohThresh_{nullptr};

    QComboBox* cbPeakMode_{nullptr};
    QDoubleSpinBox* spPeakHoldSec_{nullptr};
    QDoubleSpinBox* spPeakDecayDbSec_{nullptr};

    QDoubleSpinBox* spMinDb_{nullptr};
    QDoubleSpinBox* spMaxDb_{nullptr};
    QComboBox* cbLanguage_{nullptr};
};

} // namespace pa::ui
