#include "pa_analyzer/core/HotSwapUpdater.hpp"
#include "pa_analyzer/core/Version.hpp"
#include "pa_analyzer/ui/MainWindow.hpp"
#include "pa_analyzer/ui/Theme.hpp"

#include <QApplication>
#include <QIcon>
#include <QSettings>
#include <QTimer>
#include <memory>

int main(int argc, char* argv[]) {
    // Clean up stale .old / .new binaries left from a previous hot-swap
    pa::core::HotSwapUpdater::cleanupStaleFiles();

    bool hotSwapRestarted = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--hotswap-updated") {
            hotSwapRestarted = true;
        }
    }

    QApplication app(argc, argv);
    app.setApplicationName(QString::fromUtf8(pa::core::kAppName));
    app.setApplicationVersion(QString::fromUtf8(pa::core::kAppVersion));
    app.setOrganizationName(QStringLiteral("PAAnalyzer"));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/pa_analyzer.png")));
    app.setStyleSheet(pa::ui::theme::applicationStyleSheet());

    auto window = std::make_unique<pa::ui::MainWindow>();
    window->showMaximized();

    if (hotSwapRestarted) {
        QSettings s("PAAnalyzer", "PAAnalyzer");
        const bool resumeCapture = s.value("hotswap/resumeCapture", false).toBool();
        s.remove("hotswap/resumeCapture");
        s.remove("hotswap/previousVersion");
        if (resumeCapture) {
            QTimer::singleShot(150, window.get(), [w = window.get()]() {
                QMetaObject::invokeMethod(w, "onStartCapture", Qt::QueuedConnection);
            });
        }
    }

    return app.exec();
}
