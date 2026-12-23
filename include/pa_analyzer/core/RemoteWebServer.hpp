#pragma once

#include "pa_analyzer/dsp/FFTAnalyzer.hpp"
#include "pa_analyzer/dsp/SplMeter.hpp"

#include <QObject>
#include <QStringList>
#include <QTcpServer>
#include <cstdint>
#include <functional>
#include <vector>

class QTcpSocket;

namespace pa::core {

struct RemoteTelemetrySnapshot {
    bool capturing{false};
    bool splCalibrated{false};
    bool alarmActive{false};
    float alarmLimitDb{102.0f};
    float primaryDb{-140.0f};
    float leqADb{-140.0f};
    float fastADb{-140.0f};
    float slowADb{-140.0f};
    float fastCDb{-140.0f};
    float peakCDb{-140.0f};
    float dominantFreqHz{0.0f};
    float dominantLevelDb{-140.0f};
    std::uint32_t exceedanceCount{0};
    std::uint32_t sampleRate{48000};
    std::vector<float> spectrumPointsFreqHz; // Compact log-spaced 64-128 points for tablet canvas
    std::vector<float> spectrumPointsDb;
};

/// Embedded lightweight HTTP/JSON Remote API Server (Qt6::Network `QTcpServer`).
/// Lets sound engineers open a live dark-mode dashboard on any iPad, Android tablet,
/// or phone connected to the same Wi-Fi network to monitor SPL/Alarm & RTA remotely
/// and trigger Reset Peak Hold, Reset Leq, or Capture Trace!
class RemoteWebServer final : public QObject {
    Q_OBJECT
public:
    explicit RemoteWebServer(QObject* parent = nullptr);
    ~RemoteWebServer() override;

    bool startServer(std::uint16_t port = 8088);
    void stopServer();
    [[nodiscard]] bool isRunning() const noexcept { return server_.isListening(); }
    [[nodiscard]] std::uint16_t port() const noexcept { return port_; }
    [[nodiscard]] std::uint64_t servedRequests() const noexcept { return servedRequests_; }

    /// Returns accessible local LAN URLs (e.g. "http://192.168.1.50:8088").
    [[nodiscard]] QStringList localUrls() const;

    void updateTelemetry(const RemoteTelemetrySnapshot& snap);

signals:
    void remoteResetPeakHoldRequested();
    void remoteResetLeqRequested();
    void remoteCaptureTraceRequested();
    void serverStateChanged(bool running);

private slots:
    void onNewConnection();
    void onSocketReadyRead();

private:
    void sendHttpResponse(QTcpSocket* sock,
                          const QByteArray& statusLine,
                          const QByteArray& contentType,
                          const QByteArray& body);
    QByteArray buildStateJson() const;
    QByteArray buildDashboardHtml() const;

    QTcpServer server_;
    std::uint16_t port_{8088};
    std::uint64_t servedRequests_{0};
    RemoteTelemetrySnapshot latest_{};
};

} // namespace pa::core
