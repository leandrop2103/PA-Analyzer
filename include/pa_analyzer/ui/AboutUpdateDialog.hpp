#pragma once

#include <QDialog>
#include <QObject>
#include <QString>

class QCheckBox;
class QLabel;
class QNetworkAccessManager;
class QProgressBar;
class QPushButton;

namespace pa::ui {

struct ReleaseInfo {
    bool valid{false};
    bool isNewer{false};
    QString tagName;
    QString htmlUrl;
    QString setupAssetUrl;
    QString setupAssetName;
    QString releaseNotes;
    QString errorMessage;
};

/// Background GitHub Release checker & 1-click installer downloader.
/// Queries https://api.github.com/repos/leandrop2103/PA-Analyzer/releases/latest
class GitHubUpdater final : public QObject {
    Q_OBJECT
public:
    explicit GitHubUpdater(QObject* parent = nullptr);

    void checkLatestRelease();
    void downloadAndRunInstaller(const QString& assetUrl, const QString& fileName);

    [[nodiscard]] static bool autoCheckEnabled();
    static void setAutoCheckEnabled(bool enabled);

signals:
    void releaseChecked(const ReleaseInfo& info);
    void downloadProgress(qint64 received, qint64 total);
    void downloadFinished(bool launched, const QString& message);

private:
    QNetworkAccessManager* nam_{nullptr};
};

/// "Sobre o PA Analyzer" dialog with app metadata, author, MIT license,
/// GitHub repository link, and built-in GitHub automatic update checker/installer.
class AboutDialog final : public QDialog {
    Q_OBJECT
public:
    explicit AboutDialog(GitHubUpdater* updater, QWidget* parent = nullptr);
    void presentReleaseResult(const ReleaseInfo& info);

private slots:
    void onCheckUpdates();
    void onInstallUpdate();
    void onDownloadProgress(qint64 received, qint64 total);
    void onDownloadFinished(bool launched, const QString& msg);

private:
    GitHubUpdater* updater_{nullptr};
    ReleaseInfo latestInfo_{};

    QLabel* lblUpdateStatus_{nullptr};
    QPushButton* btnCheck_{nullptr};
    QPushButton* btnInstall_{nullptr};
    QProgressBar* progressBar_{nullptr};
    QCheckBox* chkAutoUpdate_{nullptr};
};

} // namespace pa::ui
