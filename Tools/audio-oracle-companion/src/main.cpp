#include "companion.h"
#include "webresources.h"
#include "window.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QLockFile>
#include <QMessageBox>
#include <QStandardPaths>
#include <QWebEngineNavigationRequest>

int main(int argc, char **argv) {
    WebResources resources;
    QApplication app(argc, argv);
    app.setApplicationName("audio-oracle-companion");
    app.setApplicationDisplayName("Audio Oracle Companion");
    app.setWindowIcon(QIcon(":/icon.png"));
    app.setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption({"config", "YAML configuration file", "path",
                      app.applicationDirPath() + "/config.yml"});
    parser.process(app);

    QLockFile lock(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) +
                   "/audio-oracle-companion.lock");
    if (!lock.tryLock()) {
        QMessageBox::warning(nullptr, app.applicationDisplayName(),
                             "Cannot acquire the profile lock. Check the system tray for a running instance.");
        return 1;
    }

    QString file;
    try {
        file = outputPath(parser.value("config"));
    } catch (const std::exception &e) {
        QMessageBox::critical(nullptr, app.applicationDisplayName(), QString::fromUtf8(e.what()));
        return 1;
    }

    if (auto error = resources.prepare(); !error.isEmpty()) {
        QMessageBox::critical(nullptr, app.applicationDisplayName(), error);
        return 1;
    }

    QWebEngineProfile profile("youtube-music");
    profile.setHttpCacheType(QWebEngineProfile::NoCache);
    LoginWindow view(&profile);
    view.resize(1000, 800);
    QObject::connect(view.page(), &QWebEnginePage::navigationRequested,
                     [](QWebEngineNavigationRequest &request) {
        if (request.isMainFrame() && !allowed(request.url())) request.reject();
    });
    QObject::connect(&view, &QWebEngineView::urlChanged, [&](const QUrl &url) {
        view.setWindowTitle(url.host() + " — Audio Oracle Companion — Export to " + file);
    });

    ControlWindow window(parser.value("config"), file);
    Companion companion(view, file, [&](const QString &message, bool needsLogin) {
        window.report(message, needsLogin, companion.needsNewLogin());
    }, [&](const QUrl &url) { view.load(url); });
    window.onRefresh([&] { companion.refresh(); });
    window.onSignIn([&] {
        if (!companion.needsNewLogin()) companion.showLogin();
        else if (window.confirmNewLogin()) companion.signInAgain();
    });
    companion.refresh();
    return app.exec();
}
