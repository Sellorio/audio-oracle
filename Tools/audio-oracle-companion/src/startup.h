#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

// Desktop preferences belong to the current user, even when config.yml is shared.
class Startup {
    const QString config;
    const QString entry = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                          + "/autostart/audio-oracle-companion.desktop";
    const QString preferences = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
                                + "/settings.ini";

    static QString quote(QString arg) {
        // Exec arguments are unescaped twice: first as desktop-entry strings,
        // then as quoted arguments. A literal percent is written as %%.
        arg.replace("\\", "\\\\").replace("\"", "\\\"").replace("$", "\\$").replace("`", "\\`");
        arg.replace("\\", "\\\\").replace("%", "%%").replace("\n", "\\n")
           .replace("\r", "\\r").replace("\t", "\\t");
        return '"' + arg + '"';
    }

public:
    explicit Startup(const QString &path) : config(QFileInfo(path).absoluteFilePath()) {}

    bool atLogin() const {
        if (!QFileInfo::exists(entry)) return false;
        QSettings desktop(entry, QSettings::IniFormat);
        return !desktop.value("Desktop Entry/Hidden", false).toBool();
    }

    QString setAtLogin(bool enabled) const {
        if (!enabled) {
            QFile file(entry);
            if (file.exists() && !file.remove()) return file.errorString();
            return {};
        }

        if (!QDir().mkpath(QFileInfo(entry).absolutePath()))
            return "Cannot create the autostart directory.";
        const auto contents = ("[Desktop Entry]\nType=Application\nName=Audio Oracle Companion\n"
                               "Terminal=false\nExec=" + quote(QCoreApplication::applicationFilePath())
                               + " --config " + quote(config) + '\n').toUtf8();
        QSaveFile file(entry);
        if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size() || !file.commit())
            return file.errorString();
        return {};
    }

    bool inTray() const {
        return QSettings(preferences, QSettings::IniFormat).value("startInTray", false).toBool();
    }

    QString setInTray(bool enabled) const {
        QSettings settings(preferences, QSettings::IniFormat);
        settings.setValue("startInTray", enabled);
        settings.sync();
        if (settings.status() != QSettings::NoError) return "Cannot write " + preferences;
        return {};
    }
};
