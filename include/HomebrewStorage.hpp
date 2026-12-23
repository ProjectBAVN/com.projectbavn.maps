#pragma once

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <sys/stat.h>
#include <unistd.h>

namespace HomebrewStorage {

inline QString resolveBaseDir()
{
    static const char *const candidates[] = {"/usr_data", "/rw_data", "/tmp"};
    for (const char *root : candidates) {
        const QString rootPath = QString::fromLatin1(root);
        if (!QFileInfo::exists(rootPath))
            continue;
        const QString target = rootPath + QStringLiteral("/homebrew");
        if (QDir().mkpath(target)) {
            const QString probePath = target + QStringLiteral("/.rw_probe");
            QFile probe(probePath);
            if (probe.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                probe.close();
                probe.remove();
                return target;
            }
        }
    }
    return QStringLiteral("/tmp/homebrew");
}

inline QString configPath(const QString &appId)
{
    const QString dir = resolveBaseDir() + QLatin1Char('/') + appId;
    QDir().mkpath(dir);
    return dir + QStringLiteral("/settings.json");
}

inline QJsonObject loadJson(const QString &appId)
{
    QFile file(configPath(appId));
    if (!file.open(QIODevice::ReadOnly))
        return QJsonObject();
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    return doc.isObject() ? doc.object() : QJsonObject();
}

inline bool saveJson(const QString &appId, const QJsonObject &obj, bool privateMode = false)
{
    const QString target = configPath(appId);
    const QString tmp = target + QStringLiteral(".tmp");
    QFile file(tmp);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    const QByteArray data = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    const qint64 written = file.write(data);
    file.flush();
    ::fsync(file.handle());
    file.close();
    if (written != data.size()) {
        QFile::remove(tmp);
        return false;
    }
    if (privateMode)
        ::chmod(tmp.toLocal8Bit().constData(), 0600);
    if (QFile::exists(target))
        QFile::remove(target);
    return QFile::rename(tmp, target);
}

} // namespace HomebrewStorage
