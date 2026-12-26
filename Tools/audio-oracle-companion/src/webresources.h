#pragma once

#include <QDir>
#include <QFile>
#include <QLibraryInfo>
#include <QTemporaryDir>
#include <QtWebEngineCore/qtwebenginecoreglobal.h>
#include <optional>

// Fedora packages the DevTools frontend independently of the WebEngine runtime.
// Keep the system engine's own resources and supply only the missing frontend.
class WebResources {
    std::optional<QTemporaryDir> overlay;

public:
    QString prepare() {
        const QString pack = "qtwebengine_devtools_resources.pak";
        const QDir system(qEnvironmentVariable("QTWEBENGINE_RESOURCES_PATH",
            QLibraryInfo::path(QLibraryInfo::DataPath) + "/resources"));
        if (system.exists(pack)) return {};

        if (QByteArray(qWebEngineChromiumVersion()).split('.').first() != "140")
            return "This version of Qt WebEngine needs its matching qt6-qtwebengine-devtools package.";
        overlay.emplace();
        if (!overlay->isValid()) return overlay->errorString();

        // Qt accepts one resource directory. Only link the files from the host
        // engine, which include its version-specific V8 snapshot.
        if (!system.exists("qtwebengine_resources.pak"))
            return "Cannot find Qt WebEngine resources in " + system.absolutePath();
        for (const auto &file : system.entryList({"qtwebengine_resources*.pak", "v8*.bin"}, QDir::Files)) {
            if (!QFile::link(system.absoluteFilePath(file), overlay->filePath(file)))
                return "Cannot link the Qt WebEngine resource " + file;
        }
        QFile bundled(":/" + pack);
        if (!bundled.copy(overlay->filePath(pack)))
            return "Cannot prepare the bundled Qt DevTools resource. " + bundled.errorString();

        if (!qputenv("QTWEBENGINE_RESOURCES_PATH", QFile::encodeName(overlay->path())))
            return "Cannot set the WebEngine resources directory.";
        return {};
    }
};
