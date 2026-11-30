#include "hookscatalog.h"

#include <QDir>
#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QUrl>

QList<HookInfo> HooksCatalog::enumerate(const QString &hooksDir)
{
    QList<HookInfo> hooks;
    if (hooksDir.isEmpty())
        return hooks;
    const QDir dir(hooksDir);
    if (!dir.exists())
        return hooks;
    const QFileInfoList entries = dir.entryInfoList(QDir::Files, QDir::Name);
    for (const QFileInfo &entry : entries) {
        HookInfo info;
        info.name = entry.fileName();
        info.path = entry.absoluteFilePath();
        info.isSample = info.name.endsWith(QLatin1String(".sample"));
        info.executable = entry.isExecutable();
        hooks.append(info);
    }
    return hooks;
}

bool HooksCatalog::dirExists(const QString &hooksDir)
{
    return !hooksDir.isEmpty() && QDir(hooksDir).exists();
}

QString HooksCatalog::readContent(const QString &path, QString *error)
{
    if (error)
        error->clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QObject::tr("Could not read '%1'.").arg(path);
        return QString();
    }
    const QByteArray content = file.readAll();
    file.close();
    return QString::fromUtf8(content);
}

bool HooksCatalog::openInSystemEditor(const QString &path, QString *error)
{
    if (error)
        error->clear();
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) {
        if (error)
            *error = QObject::tr("'%1' does not exist.").arg(path);
        return false;
    }
    // QDesktopServices::openUrl runs xdg-open on Linux (the system editor
    // for a script file); the handler runs detached from the dialog.
    return QDesktopServices::openUrl(QUrl::fromLocalFile(info.absoluteFilePath()));
}
