#pragma once

#include <QDialog>
#include <QObject>
#include <QString>

class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;

namespace pa::ui {

struct ReleaseInfo {
    bool valid{false};
    bool isNewer{false};
    bool isInstallerFallback{false};
    QString tagName;
    QString htmlUrl;
    QString assetUrl;
    QString assetName;
    QString expectedSha256;
    QString releaseNotes;
    QString errorMessage;
};

/// Background GitHub Release checker & Hot-Swap Self-Updater for the Qt 6 edition.
/// Delegates WinHTTP download, BCrypt SHA-256 verification, atomic NTFS rename,
/// health-check, and automatic rollback to pa::core::HotSwapUpdater.
class GitHubUpdater final : public QObject {
    Q_OBJECT
public:
    explicit GitHubUpdater(QObject* parent = nullptr);

    void checkLatestRelease();
    void performHotSwap(const ReleaseInfo& info, bool wasCapturing);

    [[nodiscard]] static bool autoCheckEnabled();
    static void setAutoCheckEnabled(bool enabled);

signals:
    void releaseChecked(const ReleaseInfo& info);
    void downloadProgress(qint64 received, qint64 total);
    void statusChanged(const QString& statusText);
    void updateFinished(bool swappedAndRestarting, const QString& message);
};

/// "Sobre o PA Analyzer" dialog with app metadata, author, MIT license,
/// GitHub repository link, and built-in 1-click Hot-Swap Auto-Updater.
class AboutDialog final : public QDialog {
    Q_OBJECT
public:
    explicit AboutDialog(GitHubUpdater* updater, bool isCapturing, QWidget* parent = nullptr);
    void presentReleaseResult(const ReleaseInfo& info);

private slots:
    void onCheckUpdates();
    void onInstallUpdate();
    void onDownloadProgress(qint64 received, qint64 total);
    void onStatusChanged(const QString& text);
    void onUpdateFinished(bool launched, const QString& msg);

private:
    GitHubUpdater* updater_{nullptr};
    bool isCapturing_{false};
    ReleaseInfo latestInfo_{};

    QLabel* lblUpdateStatus_{nullptr};
    QPushButton* btnCheck_{nullptr};
    QPushButton* btnInstall_{nullptr};
    QProgressBar* progressBar_{nullptr};
    QCheckBox* chkAutoUpdate_{nullptr};
};

} // namespace pa::ui
