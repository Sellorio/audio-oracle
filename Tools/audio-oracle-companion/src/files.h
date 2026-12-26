#pragma once

#include <QVariant>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkCookie>
#include <QSaveFile>
#include <QSet>
#include <yaml.h>
#include <stdexcept>

inline QString outputPath(const QString &config)
{
    QFile file(config);
    if (!file.open(QIODevice::ReadOnly))
        throw std::runtime_error((config + ": " + file.errorString()).toStdString());

    const QByteArray input = file.readAll();
    yaml_parser_t parser;
    yaml_document_t doc;
    if (!yaml_parser_initialize(&parser))
        throw std::bad_alloc();
    yaml_parser_set_input_string(&parser, reinterpret_cast<const unsigned char *>(input.data()), input.size());
    const bool ok = yaml_parser_load(&parser, &doc);
    yaml_parser_delete(&parser);
    if (!ok)
        throw std::runtime_error("Invalid YAML in " + config.toStdString());

    auto scalar = [&](int index) {
        auto node = yaml_document_get_node(&doc, index);
        if (!node || node->type != YAML_SCALAR_NODE) return QString();
        return QString::fromUtf8(reinterpret_cast<char *>(node->data.scalar.value), node->data.scalar.length);
    };
    QString dir;
    int count = 0;
    auto root = yaml_document_get_root_node(&doc);
    if (root && root->type == YAML_MAPPING_NODE) {
        for (auto p = root->data.mapping.pairs.start; p != root->data.mapping.pairs.top; ++p) {
            if (scalar(p->key) == "dataPath") {
                ++count;
                dir = scalar(p->value);
            }
        }
    }
    yaml_document_delete(&doc);
    if (count != 1 || dir.trimmed().isEmpty() || dir.contains(QChar::Null))
        throw std::runtime_error("Set dataPath to a directory in " + config.toStdString());

    return QDir::cleanPath(QFileInfo(config).absoluteDir().absoluteFilePath(dir) + "/cookies-youtube.txt");
}

class MusicCookies {
    QList<QNetworkCookie> cookies;
    static bool active(const QNetworkCookie &cookie) {
        return cookie.isSessionCookie() || cookie.expirationDate() > QDateTime::currentDateTimeUtc();
    }

public:
    bool readSnapshot(const QVariant &result) {
        if (result.typeId() != QMetaType::QVariantList) return false;
        for (const auto &item : result.toList()) {
            const auto data = item.toMap();
            for (const auto key : {"name", "value", "domain", "path"})
                if (data.value(key).typeId() != QMetaType::QString) return false;
            if (data.value("secure").typeId() != QMetaType::Bool ||
                data.value("session").typeId() != QMetaType::Bool) return false;
            QNetworkCookie cookie(data.value("name").toString().toUtf8(),
                                  data.value("value").toString().toUtf8());
            cookie.setDomain(data.value("domain").toString());
            cookie.setPath(data.value("path").toString());
            cookie.setSecure(data.value("secure").toBool());
            if (!data.value("session").toBool()) {
                bool ok = false;
                const double seconds = data.value("expires").toDouble(&ok);
                if (!ok || !(seconds > 0 && seconds < 253402300800.0)) return false;
                cookie.setExpirationDate(QDateTime::fromSecsSinceEpoch(qint64(seconds)));
            }
            add(cookie);
        }
        return true;
    }

    bool hasSession() const {
        // Reject a transient visitor-only result before replacing the previous file.
        QSet<QByteArray> names;
        for (const auto &cookie : cookies) {
            if (active(cookie) && !cookie.value().isEmpty()) names.insert(cookie.name());
        }
        return (names.contains("SID") && names.contains("SAPISID")) ||
               (names.contains("__Secure-1PSID") && names.contains("__Secure-1PAPISID")) ||
               (names.contains("__Secure-3PSID") && names.contains("__Secure-3PAPISID"));
    }

    void add(const QNetworkCookie &cookie) {
        const auto domain = cookie.domain();
        if (domain != ".youtube.com" && domain != "music.youtube.com" && domain != ".music.youtube.com")
            return;
        if (!cookie.path().isEmpty() && cookie.path() != "/") return;

        cookies.append(cookie);
    }

    QString save(const QString &path) const {
        auto clean = [](QByteArray value) {
            return value.replace("\t", "").replace("\r", "").replace("\n", "");
        };
        QByteArray rows;
        for (const auto &c : cookies) {
            if (!active(c)) continue;
            const auto expires = c.isSessionCookie() ? 0 : c.expirationDate().toSecsSinceEpoch();
            // Audio Oracle treats every line starting with # as a comment.
            rows += c.domain().toUtf8() + (c.domain().startsWith('.') ? "\tTRUE" : "\tFALSE");
            rows += c.isSecure() ? "\t/\tTRUE\t" : "\t/\tFALSE\t";
            rows += QByteArray::number(expires) + '\t' + clean(c.name()) + '\t' + clean(c.value()) + '\n';
        }
        if (rows.isEmpty()) return "No cookies for YouTube Music";
        if (!QDir().mkpath(QFileInfo(path).absolutePath())) return "Cannot create output directory";

        QSaveFile file(path);
        const auto content = "# Netscape HTTP Cookie File\n# Generated by Audio Oracle Companion\n\n" + rows;
        if (!file.open(QIODevice::WriteOnly) ||
            !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
            file.write(content) != content.size() || !file.commit())
            return "Cannot save " + path + " — " + file.errorString();
        return {};
    }
};
