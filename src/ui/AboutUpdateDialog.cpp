#include "pa_analyzer/ui/AboutUpdateDialog.hpp"

#include "pa_analyzer/core/Version.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPixmap>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

namespace pa::ui {

GitHubUpdater::GitHubUpdater(QObject* parent)
    : QObject(parent)
    , nam_(new QNetworkAccessManager(this)) {}

bool GitHubUpdater::autoCheckEnabled() {
    QSettings s("PAAnalyzer", "PAAnalyzer");
    return s.value("updates/autoCheck", true).toBool();
}

void GitHubUpdater::setAutoCheckEnabled(bool enabled) {
    QSettings s("PAAnalyzer", "PAAnalyzer");
    s.setValue("updates/autoCheck", enabled);
}

void GitHubUpdater::checkLatestRelease() {
    QNetworkRequest req{QUrl(QString::fromUtf8(core::kGithubLatestApiUrl))};
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("PA-Analyzer/%1").arg(QString::fromUtf8(core::kAppVersion)));
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply* reply = nam_->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        ReleaseInfo info;

        if (reply->error() != QNetworkReply::NoError) {
            info.valid = false;
            info.errorMessage = reply->errorString();
            emit releaseChecked(info);
            return;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        if (!doc.isObject()) {
            info.valid = false;
            info.errorMessage = QStringLiteral("Resposta JSON inválida do GitHub.");
            emit releaseChecked(info);
            return;
        }

        const QJsonObject obj = doc.object();
        info.tagName = obj.value(QStringLiteral("tag_name")).toString();
        info.htmlUrl = obj.value(QStringLiteral("html_url")).toString();
        info.releaseNotes = obj.value(QStringLiteral("body")).toString();
        if (info.tagName.isEmpty()) {
            info.valid = false;
            info.errorMessage = QStringLiteral("Nenhuma release encontrada no repositório.");
            emit releaseChecked(info);
            return;
        }

        info.valid = true;
        info.isNewer = core::isRemoteVersionNewer(info.tagName.toStdString(), core::kAppVersion);

        // Prefer PAAnalyzer_Setup.exe asset for seamless 1-click auto-update
        const QJsonArray assets = obj.value(QStringLiteral("assets")).toArray();
        for (const auto& item : assets) {
            const QJsonObject a = item.toObject();
            const QString name = a.value(QStringLiteral("name")).toString();
            const QString url = a.value(QStringLiteral("browser_download_url")).toString();
            if (name.contains(QStringLiteral("Setup"), Qt::CaseInsensitive) && name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
                info.setupAssetName = name;
                info.setupAssetUrl = url;
                break;
            }
            if (info.setupAssetUrl.isEmpty() && name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
                info.setupAssetName = name;
                info.setupAssetUrl = url;
            }
        }

        emit releaseChecked(info);
    });
}

void GitHubUpdater::downloadAndRunInstaller(const QString& assetUrl, const QString& fileName) {
    if (assetUrl.isEmpty()) {
        emit downloadFinished(false, QStringLiteral("URL do instalador vazia."));
        return;
    }

    const QString tempDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    const QString outPath = QDir(tempDir).filePath(fileName.isEmpty() ? QStringLiteral("PAAnalyzer_Update_Setup.exe") : fileName);

    QFile::remove(outPath);
    auto* outFile = new QFile(outPath, this);
    if (!outFile->open(QIODevice::WriteOnly)) {
        delete outFile;
        emit downloadFinished(false, QStringLiteral("Não foi possível criar arquivo temporário em %1").arg(outPath));
        return;
    }

    QNetworkRequest req{QUrl(assetUrl)};
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("PA-Analyzer/%1").arg(QString::fromUtf8(core::kAppVersion)));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply* reply = nam_->get(req);
    connect(reply, &QNetworkReply::downloadProgress, this, &GitHubUpdater::downloadProgress);
    connect(reply, &QNetworkReply::readyRead, this, [reply, outFile]() {
        outFile->write(reply->readAll());
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, outFile, outPath]() {
        outFile->write(reply->readAll());
        outFile->flush();
        outFile->close();
        outFile->deleteLater();
        reply->deleteLater();

        if (reply->error() != QNetworkReply::NoError) {
            emit downloadFinished(false, QStringLiteral("Falha no download: %1").arg(reply->errorString()));
            return;
        }

        // Launch the downloaded installer and exit current app so files can be updated cleanly
        const bool started = QProcess::startDetached(outPath, {QStringLiteral("/SILENT"), QStringLiteral("/RESTARTAPPLICATIONS")});
        if (!started) {
            const bool normalStart = QProcess::startDetached(outPath, {});
            if (!normalStart) {
                emit downloadFinished(false, QStringLiteral("Instalador baixado em %1, mas não pôde ser iniciado automaticamente.").arg(outPath));
                return;
            }
        }
        emit downloadFinished(true, QStringLiteral("Instalador iniciado! O aplicativo será fechado para concluir a atualização."));
        QApplication::quit();
    });
}

// ============================================================================
// AboutDialog
// ============================================================================

AboutDialog::AboutDialog(GitHubUpdater* updater, QWidget* parent)
    : QDialog(parent)
    , updater_(updater) {
    setWindowTitle(QStringLiteral("Sobre — %1 v%2")
                       .arg(QString::fromUtf8(core::kAppName), QString::fromUtf8(core::kAppVersion)));
    setMinimumWidth(520);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(12);

    // Header row: App Icon + Title + Version + Author
    auto* headerRow = new QHBoxLayout();
    headerRow->setSpacing(14);

    auto* iconLbl = new QLabel(this);
    const QPixmap pix(QStringLiteral(":/icons/pa_analyzer.png"));
    iconLbl->setPixmap(pix.scaled(72, 72, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    headerRow->addWidget(iconLbl, 0, Qt::AlignTop);

    auto* titleCol = new QVBoxLayout();
    auto* lblTitle = new QLabel(QStringLiteral("<span style='font-size:15pt; font-weight:700; color:#E6ECF5;'>%1</span> "
                                               "<span style='font-size:11pt; font-weight:700; color:#29B6F6;'>v%2</span>")
                                    .arg(QString::fromUtf8(core::kAppName), QString::fromUtf8(core::kAppVersion)),
                                this);
    auto* lblAuthor = new QLabel(QStringLiteral("<b>Autor:</b> %1<br>"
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

    // Description panel
    auto* descFrame = new QFrame(this);
    descFrame->setObjectName(QStringLiteral("panelFrame"));
    auto* descLayout = new QVBoxLayout(descFrame);
    auto* lblDesc = new QLabel(
        QStringLiteral("Analisador acústico em tempo real e sistema de auxílio ao alinhamento de PA "
                       "desenvolvido em <b>C++20, Qt 6.8 e WASAPI Nativo</b> para Windows 10 e 11.<br><br>"
                       "• <b>RTA Pro:</b> FFT até 16384 pts, barras ISO 1/1 e 1/3 de oitava, suavização até 1/48 oitava e Espectrograma 2D.<br>"
                       "• <b>Alinhamento Dual-Channel:</b> Função de Transferência H1(f), Magnitude, Fase, Coerência, Live IR e Auto Delay Finder (GCC-PHAT).<br>"
                       "• <b>Monitoramento de Show:</b> Filtros digitais IEC 61672 A/C/Z, calibração 94/114 dB SPL, semáforo LAeq e Gerador Interno.<br>"
                       "• <b>Regra de Versionamento:</b> incremento +0.0.1 até x.y.9 → x.(y+1).1."),
        descFrame);
    lblDesc->setWordWrap(true);
    lblDesc->setStyleSheet(QStringLiteral("color: #C4D0E3; font-size: 9.2pt;"));
    descLayout->addWidget(lblDesc);
    root->addWidget(descFrame);

    // Auto-Update Box
    auto* updFrame = new QFrame(this);
    updFrame->setObjectName(QStringLiteral("panelFrame"));
    auto* updLayout = new QVBoxLayout(updFrame);

    lblUpdateStatus_ = new QLabel(
        QStringLiteral("Versão instalada: <b>v%1</b>. Clique abaixo para buscar atualizações no GitHub.")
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
    btnInstall_ = new QPushButton(QStringLiteral("Baixar e Instalar Atualização"), updFrame);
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
        connect(updater_, &GitHubUpdater::downloadFinished, this, &AboutDialog::onDownloadFinished);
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
        lblUpdateStatus_->setText(
            QStringLiteral("🚀 <b>Nova versão disponível: %1</b> (atual: v%2)!")
                .arg(info.tagName, QString::fromUtf8(core::kAppVersion)));
        btnInstall_->setVisible(true);
        btnInstall_->setText(!info.setupAssetUrl.isEmpty()
            ? QStringLiteral("Baixar e Instalar %1").arg(info.tagName)
            : QStringLiteral("Abrir Página de Download (%1)").arg(info.tagName));
    } else {
        lblUpdateStatus_->setText(
            QStringLiteral("✔ Você já está utilizando a versão mais recente (<b>v%1</b>).")
                .arg(QString::fromUtf8(core::kAppVersion)));
        btnInstall_->setVisible(false);
    }
}

void AboutDialog::onInstallUpdate() {
    if (!updater_ || !latestInfo_.valid) return;
    if (latestInfo_.setupAssetUrl.isEmpty()) {
        QDesktopServices::openUrl(QUrl(latestInfo_.htmlUrl.isEmpty()
            ? QString::fromUtf8(core::kGithubReleasesUrl)
            : latestInfo_.htmlUrl));
        return;
    }
    btnInstall_->setEnabled(false);
    btnCheck_->setEnabled(false);
    progressBar_->setVisible(true);
    progressBar_->setValue(0);
    lblUpdateStatus_->setText(QStringLiteral("Baixando %1 do GitHub...").arg(latestInfo_.setupAssetName));
    updater_->downloadAndRunInstaller(latestInfo_.setupAssetUrl, latestInfo_.setupAssetName);
}

void AboutDialog::onDownloadProgress(qint64 received, qint64 total) {
    if (total > 0) {
        progressBar_->setValue(static_cast<int>((received * 100) / total));
    }
}

void AboutDialog::onDownloadFinished(bool launched, const QString& msg) {
    btnInstall_->setEnabled(!launched);
    btnCheck_->setEnabled(true);
    lblUpdateStatus_->setText(msg);
}

} // namespace pa::ui
