#include "pa_analyzer/ui/AboutUpdateDialog.hpp"

#include "pa_analyzer/core/HotSwapUpdater.hpp"
#include "pa_analyzer/core/Version.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMetaObject>
#include <QPixmap>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

#include <thread>

namespace pa::ui {

GitHubUpdater::GitHubUpdater(QObject* parent)
    : QObject(parent) {}

bool GitHubUpdater::autoCheckEnabled() {
    QSettings s("PAAnalyzer", "PAAnalyzer");
    return s.value("updates/autoCheck", true).toBool();
}

void GitHubUpdater::setAutoCheckEnabled(bool enabled) {
    QSettings s("PAAnalyzer", "PAAnalyzer");
    s.setValue("updates/autoCheck", enabled);
}

void GitHubUpdater::checkLatestRelease() {
    std::thread([this]() {
        const core::HotSwapReleaseInfo raw = core::HotSwapUpdater::checkLatestRelease(/*preferNative=*/false);
        ReleaseInfo info;
        info.valid = raw.valid;
        info.isNewer = raw.isNewer;
        info.isInstallerFallback = raw.isInstallerFallback;
        info.tagName = QString::fromStdString(raw.tagName);
        info.htmlUrl = QString::fromStdString(raw.htmlUrl);
        info.assetName = QString::fromStdString(raw.assetName);
        info.assetUrl = QString::fromStdString(raw.assetUrl);
        info.expectedSha256 = QString::fromStdString(raw.expectedSha256);
        info.releaseNotes = QString::fromStdString(raw.releaseNotes);
        info.errorMessage = QString::fromStdString(raw.errorMessage);

        QMetaObject::invokeMethod(this, [this, info]() {
            emit releaseChecked(info);
        }, Qt::QueuedConnection);
    }).detach();
}

void GitHubUpdater::performHotSwap(const ReleaseInfo& info, bool wasCapturing) {
    if (info.assetUrl.isEmpty()) {
        emit updateFinished(false, QStringLiteral("URL do executável de atualização vazia."));
        return;
    }

    // Persist active capture state so the new process resumes seamlessly after hot-swap
    {
        QSettings s("PAAnalyzer", "PAAnalyzer");
        s.setValue("hotswap/resumeCapture", wasCapturing);
        s.setValue("hotswap/previousVersion", QString::fromUtf8(core::kAppVersion));
    }

    std::thread([this, info]() {
        if (info.isInstallerFallback) {
            // Fallback for older releases containing only Setup.exe
            const QString tempDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
            const std::wstring targetPath = QDir(tempDir).filePath(info.assetName).toStdWString();
            // downloadAndStage appends ".new"
            QMetaObject::invokeMethod(this, [this, name = info.assetName]() {
                emit statusChanged(QStringLiteral("Baixando instalador %1...").arg(name));
            }, Qt::QueuedConnection);

            const auto dl = core::HotSwapUpdater::downloadAndStage(
                info.assetUrl.toStdString(),
                info.expectedSha256.toStdString(),
                targetPath,
                [this](std::uint64_t rx, std::uint64_t tot) {
                    QMetaObject::invokeMethod(this, [this, rx, tot]() {
                        emit downloadProgress(static_cast<qint64>(rx), static_cast<qint64>(tot));
                    }, Qt::QueuedConnection);
                });

            if (!dl.ok) {
                QMetaObject::invokeMethod(this, [this, err = QString::fromStdString(dl.errorMessage)]() {
                    emit updateFinished(false, err);
                }, Qt::QueuedConnection);
                return;
            }

            const QString installerPath = QString::fromStdString(dl.stagedPath);
            const QString finalInstaller = installerPath.endsWith(QStringLiteral(".new"))
                ? installerPath.left(installerPath.size() - 4)
                : installerPath;
            QFile::remove(finalInstaller);
            QFile::rename(installerPath, finalInstaller);

            const bool launched = QProcess::startDetached(finalInstaller, {QStringLiteral("/SILENT")})
                               || QProcess::startDetached(finalInstaller, {});
            QMetaObject::invokeMethod(this, [this, launched]() {
                if (launched) {
                    emit updateFinished(true, QStringLiteral("Instalador iniciado! Reiniciando..."));
                    QApplication::quit();
                } else {
                    emit updateFinished(false, QStringLiteral("Falha ao iniciar o instalador baixado."));
                }
            }, Qt::QueuedConnection);
            return;
        }

        // True in-place NTFS Hot-Swap!
        const std::wstring exePath = core::HotSwapUpdater::currentExecutablePath();

        QMetaObject::invokeMethod(this, [this, tag = info.tagName]() {
            emit statusChanged(QStringLiteral("Baixando %1 em modo Hot-Swap e validando SHA-256...").arg(tag));
        }, Qt::QueuedConnection);

        const auto dl = core::HotSwapUpdater::downloadAndStage(
            info.assetUrl.toStdString(),
            info.expectedSha256.toStdString(),
            exePath,
            [this](std::uint64_t rx, std::uint64_t tot) {
                QMetaObject::invokeMethod(this, [this, rx, tot]() {
                    emit downloadProgress(static_cast<qint64>(rx), static_cast<qint64>(tot));
                }, Qt::QueuedConnection);
            });

        if (!dl.ok) {
            QMetaObject::invokeMethod(this, [this, err = QString::fromStdString(dl.errorMessage)]() {
                emit updateFinished(false, err);
            }, Qt::QueuedConnection);
            return;
        }

        QMetaObject::invokeMethod(this, [this]() {
            emit statusChanged(QStringLiteral("Aplicando Hot-Swap atômico e verificando inicialização da nova versão..."));
        }, Qt::QueuedConnection);

        const std::wstring stagedW = exePath + L".new";
        const auto sw = core::HotSwapUpdater::applySwapAndRestart(exePath, stagedW, L"--hotswap-updated", 900);

        QMetaObject::invokeMethod(this, [this, sw]() {
            if (sw.ok) {
                emit updateFinished(true, QStringLiteral("✔ Hot-Swap concluído! Reabrindo na nova versão..."));
                QApplication::quit();
            } else {
                emit updateFinished(false, QString::fromStdString(sw.errorMessage));
            }
        }, Qt::QueuedConnection);
    }).detach();
}

// ============================================================================
// AboutDialog
// ============================================================================

AboutDialog::AboutDialog(GitHubUpdater* updater, bool isCapturing, QWidget* parent)
    : QDialog(parent)
    , updater_(updater)
    , isCapturing_(isCapturing) {
    setWindowTitle(QStringLiteral("Sobre — %1 v%2")
                       .arg(QString::fromUtf8(core::kAppName), QString::fromUtf8(core::kAppVersion)));
    setMinimumWidth(540);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(12);

    auto* headerRow = new QHBoxLayout();
    headerRow->setSpacing(14);

    auto* iconLbl = new QLabel(this);
    const QPixmap pix(QStringLiteral(":/icons/pa_analyzer.png"));
    iconLbl->setPixmap(pix.scaled(72, 72, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    headerRow->addWidget(iconLbl, 0, Qt::AlignTop);

    auto* titleCol = new QVBoxLayout();
    auto* lblTitle = new QLabel(
        QStringLiteral("<span style='font-size:15pt; font-weight:700; color:#E6ECF5;'>%1</span> "
                       "<span style='font-size:11pt; font-weight:700; color:#29B6F6;'>v%2</span>")
            .arg(QString::fromUtf8(core::kAppName), QString::fromUtf8(core::kAppVersion)),
        this);
    auto* lblAuthor = new QLabel(
        QStringLiteral("<b>Autor:</b> %1<br>"
                       "<b>Licença:</b> %2 (Código Aberto)<br>"
                       "<b>Repositório:</b> <a style='color:#29B6F6;' href='%3'>%3</a>")
            .arg(QString::fromUtf8(core::kAppAuthor),
                 QString::fromUtf8(core::kAppLicense),
                 QString::fromUtf8(core::kGithubRepoUrl)),
        this);
    lblAuthor->setOpenExternalLinks(true);
    lblAuthor->setTextFormat(Qt::RichText);

    titleCol->addWidget(lblTitle);
    titleCol->addWidget(lblAuthor);
    headerRow->addLayout(titleCol, 1);
    root->addLayout(headerRow);

    auto* descFrame = new QFrame(this);
    descFrame->setObjectName(QStringLiteral("panelFrame"));
    auto* descLayout = new QVBoxLayout(descFrame);
    auto* lblDesc = new QLabel(
        QStringLiteral("Analisador acústico em tempo real e sistema de auxílio ao alinhamento de PA "
                       "desenvolvido em <b>C++20, Qt 6.8 e WASAPI Nativo</b> para Windows 10 e 11.<br><br>"
                       "• <b>RTA Pro:</b> FFT até 16384 pts, barras ISO 1/1 e 1/3 de oitava, suavização até 1/48 oitava e Espectrograma 2D.<br>"
                       "• <b>Alinhamento Dual-Channel:</b> Função de Transferência H1(f), Magnitude, Fase, Coerência, Live IR e Auto Delay Finder (GCC-PHAT).<br>"
                       "• <b>Monitoramento de Show:</b> Filtros digitais IEC 61672 A/C/Z, calibração 94/114 dB SPL, semáforo LAeq e Gerador Interno.<br>"
                       "• <b>Atualização Hot-Swap:</b> troca atômica do executável com validação SHA-256, preservação da sessão e <i>rollback</i> automático."),
        descFrame);
    lblDesc->setWordWrap(true);
    lblDesc->setStyleSheet(QStringLiteral("color: #C4D0E3; font-size: 9.2pt;"));
    descLayout->addWidget(lblDesc);
    root->addWidget(descFrame);

    auto* updFrame = new QFrame(this);
    updFrame->setObjectName(QStringLiteral("panelFrame"));
    auto* updLayout = new QVBoxLayout(updFrame);

    lblUpdateStatus_ = new QLabel(
        QStringLiteral("Versão instalada: <b>v%1</b>. Atualizações via <b>Hot-Swap</b> (sem instalador manual).")
            .arg(QString::fromUtf8(core::kAppVersion)),
        updFrame);
    lblUpdateStatus_->setWordWrap(true);
    updLayout->addWidget(lblUpdateStatus_);

    progressBar_ = new QProgressBar(updFrame);
    progressBar_->setRange(0, 100);
    progressBar_->setValue(0);
    progressBar_->setVisible(false);
    updLayout->addWidget(progressBar_);

    chkAutoUpdate_ = new QCheckBox(QStringLiteral("Verificar atualizações automaticamente ao abrir o aplicativo"), updFrame);
    chkAutoUpdate_->setChecked(GitHubUpdater::autoCheckEnabled());
    connect(chkAutoUpdate_, &QCheckBox::toggled, this, [](bool checked) {
        GitHubUpdater::setAutoCheckEnabled(checked);
    });
    updLayout->addWidget(chkAutoUpdate_);

    auto* updBtns = new QHBoxLayout();
    btnCheck_ = new QPushButton(QStringLiteral("Verificar Atualizações"), updFrame);
    btnInstall_ = new QPushButton(QStringLiteral("Hot-Swap Agora"), updFrame);
    btnInstall_->setObjectName(QStringLiteral("btnStart"));
    btnInstall_->setVisible(false);

    auto* btnOpenGithub = new QPushButton(QStringLiteral("Abrir GitHub"), updFrame);
    auto* btnClose = new QPushButton(QStringLiteral("Fechar"), updFrame);

    updBtns->addWidget(btnCheck_);
    updBtns->addWidget(btnInstall_);
    updBtns->addStretch(1);
    updBtns->addWidget(btnOpenGithub);
    updBtns->addWidget(btnClose);
    updLayout->addLayout(updBtns);

    root->addWidget(updFrame);

    connect(btnCheck_, &QPushButton::clicked, this, &AboutDialog::onCheckUpdates);
    connect(btnInstall_, &QPushButton::clicked, this, &AboutDialog::onInstallUpdate);
    connect(btnOpenGithub, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QString::fromUtf8(core::kGithubRepoUrl)));
    });
    connect(btnClose, &QPushButton::clicked, this, &QDialog::accept);

    if (updater_) {
        connect(updater_, &GitHubUpdater::releaseChecked, this, &AboutDialog::presentReleaseResult);
        connect(updater_, &GitHubUpdater::downloadProgress, this, &AboutDialog::onDownloadProgress);
        connect(updater_, &GitHubUpdater::statusChanged, this, &AboutDialog::onStatusChanged);
        connect(updater_, &GitHubUpdater::updateFinished, this, &AboutDialog::onUpdateFinished);
    }
}

void AboutDialog::onCheckUpdates() {
    if (!updater_) return;
    btnCheck_->setEnabled(false);
    btnInstall_->setVisible(false);
    lblUpdateStatus_->setText(QStringLiteral("Consultando GitHub Releases (%1/%2)...")
                                  .arg(QString::fromUtf8(core::kGithubOwner), QString::fromUtf8(core::kGithubRepo)));
    updater_->checkLatestRelease();
}

void AboutDialog::presentReleaseResult(const ReleaseInfo& info) {
    latestInfo_ = info;
    btnCheck_->setEnabled(true);

    if (!info.valid) {
        lblUpdateStatus_->setText(QStringLiteral("⚠ Não foi possível verificar atualizações: %1").arg(info.errorMessage));
        return;
    }

    if (info.isNewer) {
        const QString modeHint = info.isInstallerFallback
            ? QStringLiteral(" (via instalador)")
            : QStringLiteral(" (Hot-Swap instantâneo + SHA-256)");
        lblUpdateStatus_->setText(
            QStringLiteral("🚀 <b>Nova versão disponível: %1</b> (atual: v%2)%3")
                .arg(info.tagName, QString::fromUtf8(core::kAppVersion), modeHint));
        btnInstall_->setVisible(true);
        btnInstall_->setText(info.isInstallerFallback
            ? QStringLiteral("Baixar e Instalar %1").arg(info.tagName)
            : QStringLiteral("Hot-Swap para %1").arg(info.tagName));
    } else {
        lblUpdateStatus_->setText(
            QStringLiteral("✔ Você já está utilizando a versão mais recente (<b>v%1</b>).")
                .arg(QString::fromUtf8(core::kAppVersion)));
        btnInstall_->setVisible(false);
    }
}

void AboutDialog::onInstallUpdate() {
    if (!updater_ || !latestInfo_.valid) return;
    if (latestInfo_.assetUrl.isEmpty()) {
        QDesktopServices::openUrl(QUrl(latestInfo_.htmlUrl.isEmpty()
            ? QString::fromUtf8(core::kGithubReleasesUrl)
            : latestInfo_.htmlUrl));
        return;
    }
    btnInstall_->setEnabled(false);
    btnCheck_->setEnabled(false);
    progressBar_->setVisible(true);
    progressBar_->setValue(0);
    updater_->performHotSwap(latestInfo_, isCapturing_);
}

void AboutDialog::onDownloadProgress(qint64 received, qint64 total) {
    if (total > 0) {
        progressBar_->setValue(static_cast<int>((received * 100) / total));
    }
}

void AboutDialog::onStatusChanged(const QString& text) {
    lblUpdateStatus_->setText(text);
}

void AboutDialog::onUpdateFinished(bool launched, const QString& msg) {
    btnInstall_->setEnabled(!launched);
    btnCheck_->setEnabled(true);
    lblUpdateStatus_->setText(msg);
}

} // namespace pa::ui
