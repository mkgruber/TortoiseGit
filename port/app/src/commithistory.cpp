#include "commithistory.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTextStream>

QString CommitHistory::defaultFilePath()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    if (base.isEmpty())
        return QString();
    return QDir(base).filePath(QStringLiteral("commit-history.txt"));
}

QStringList CommitHistory::load(const QString &filePath)
{
    const QString path = filePath.isEmpty() ? defaultFilePath() : filePath;
    QStringList messages;
    if (path.isEmpty())
        return messages;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return messages;   // no file yet -> no history

    QString block;
    QTextStream in(&file);
    while (!in.atEnd()) {
        const QString line = in.readLine();
        if (line.trimmed().isEmpty()) {
            if (!block.trimmed().isEmpty())
                messages.append(block.trimmed());
            block.clear();
        } else {
            if (!block.isEmpty())
                block += QLatin1Char('\n');
            block += line;
        }
    }
    if (!block.trimmed().isEmpty())
        messages.append(block.trimmed());
    return messages;
}

void CommitHistory::append(const QString &message, const QString &filePath)
{
    const QString trimmed = message.trimmed();
    if (trimmed.isEmpty())
        return;
    const QString path = filePath.isEmpty() ? defaultFilePath() : filePath;
    if (path.isEmpty())
        return;

    QStringList history = load(path);
    history.removeAll(trimmed);
    history.prepend(trimmed);
    while (history.size() > MaxEntries)
        history.removeLast();

    const QDir dir = QFileInfo(path).absoluteDir();
    if (!dir.mkpath(QStringLiteral(".")))
        return;

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
        return;
    QTextStream out(&file);
    for (int i = 0; i < history.size(); ++i) {
        if (i > 0)
            out << "\n";
        out << history.at(i) << "\n";
    }
}
