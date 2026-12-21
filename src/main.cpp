#include "pa_analyzer/core/Version.hpp"
#include "pa_analyzer/ui/MainWindow.hpp"
#include "pa_analyzer/ui/Theme.hpp"

#include <QApplication>
#include <QIcon>
#include <memory>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QString::fromUtf8(pa::core::kAppName));
    app.setApplicationVersion(QString::fromUtf8(pa::core::kAppVersion));
    app.setOrganizationName(QStringLiteral("PAAnalyzer"));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/pa_analyzer.png")));
    app.setStyleSheet(pa::ui::theme::applicationStyleSheet());

    auto window = std::make_unique<pa::ui::MainWindow>();
    window->show();
    return app.exec();
}
