#include "pa_analyzer/core/HotSwapUpdater.hpp"
#include "pa_analyzer/core/I18n.hpp"
#include "pa_analyzer/core/Version.hpp"
#include "pa_analyzer/ui/MainWindow.hpp"
#include "pa_analyzer/ui/Theme.hpp"

#include <QApplication>
#include <QIcon>
#include <QSettings>
#include <QTimer>
#include <algorithm>
#include <memory>

int main(int argc, char* argv[]) {
    // Clean up stale .old / .new binaries left from a previous hot-swap
    pa::core::HotSwapUpdater::cleanupStaleFiles();

    bool hotSwapRestarted = false;
    std::string cliLang;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--hotswap-updated") {
            hotSwapRestarted = true;
        } else if (arg.rfind("--lang=", 0) == 0) {
            cliLang = std::string(arg.substr(7));
        }
    }

    QApplication app(argc, argv);
    app.setApplicationName(QString::fromUtf8(pa::core::kAppName));
    app.setApplicationVersion(QString::fromUtf8(pa::core::kAppVersion));
    app.setOrganizationName(QStringLiteral("PAAnalyzer"));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/pa_analyzer.png")));
    app.setStyleSheet(pa::ui::theme::applicationStyleSheet());

    // Resolve saved language preference (defaults to SystemAuto -> OS language!)
    {
        QSettings s(QStringLiteral("PAAnalyzer"), QStringLiteral("PAAnalyzer"));
        const int langVal = std::clamp(s.value(QStringLiteral("ui/languagePref"), 0).toInt(), 0, 3);
        pa::core::i18n::setLanguagePreference(static_cast<pa::core::i18n::LanguagePref>(langVal));
        if (!cliLang.empty()) {
            pa::core::i18n::setCliLanguageOverride(cliLang);
        }
    }

    std::unique_ptr<pa::ui::MainWindow> window;
    std::function<void()> createAndShowWindow;
    createAndShowWindow = [&]() {
        const bool wasNormal = (window && !window->isMaximized());
        const QByteArray savedGeom = wasNormal ? window->saveGeometry() : QByteArray{};
        window.reset();

        window = std::make_unique<pa::ui::MainWindow>();
        QObject::connect(window.get(), &pa::ui::MainWindow::languageSwitchRequested, &app, [&]() {
            QTimer::singleShot(0, &app, createAndShowWindow);
        });

        if (wasNormal && !savedGeom.isEmpty()) {
            window->restoreGeometry(savedGeom);
            window->show();
        } else {
            window->showMaximized();
        }
    };

    createAndShowWindow();

    // The previous instance holds a Windows image lock on <exe>.old until its 900ms health check
    // and Qt shutdown finish, so retry cleanup after it exits if .old/.new still remain.
    if (hotSwapRestarted) {
        for (int delayMs : {1500, 3500, 7000}) {
            QTimer::singleShot(delayMs, &app, []() {
                pa::core::HotSwapUpdater::cleanupStaleFiles();
            });
        }
    }

    if (hotSwapRestarted) {
        QSettings s(QStringLiteral("PAAnalyzer"), QStringLiteral("PAAnalyzer"));
        const bool resumeCapture = s.value(QStringLiteral("hotswap/resumeCapture"), false).toBool();
        s.remove(QStringLiteral("hotswap/resumeCapture"));
        s.remove(QStringLiteral("hotswap/previousVersion"));
        if (resumeCapture) {
            QTimer::singleShot(150, window.get(), [w = window.get()]() {
                QMetaObject::invokeMethod(w, "onStartCapture", Qt::QueuedConnection);
            });
        }
    }

    return app.exec();
}
