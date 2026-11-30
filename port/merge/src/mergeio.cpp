// mergeio implementation — see mergeio.h.

#include "mergeio.h"

#include <QFile>
#include <QSaveFile>

namespace merge {

FileContent readFile(const QString &path)
{
    FileContent content;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        content.error = QStringLiteral("cannot read '%1': %2")
                            .arg(path, file.errorString());
        return content;
    }
    content.bytes = file.readAll();
    content.binary = content.bytes.contains('\0');

    // Valid UTF-8 decodes and re-encodes byte-identically (invalid
    // sequences would turn into U+FFFD and change the bytes); anything
    // else falls back to byte-preserving Latin-1.
    content.text = QString::fromUtf8(content.bytes);
    if (content.text.toUtf8() != content.bytes) {
        content.utf8 = false;
        content.text = QString::fromLatin1(content.bytes);
    }
    return content;
}

QStringList FileContent::lines() const
{
    return MergeModel::splitLines(text);
}

QString normalizeEol(const QString &text)
{
    return QString(text).replace(QLatin1String("\r\n"), QLatin1String("\n"));
}

bool writeFile(const QString &path, const QString &normalizedText, EolStyle eol,
               bool utf8, QString *error)
{
    QString text = normalizedText;
    text.remove(QLatin1Char('\r')); // editor content may contain pasted CR bytes
    if (eol == EolStyle::Crlf)
        text.replace(QLatin1Char('\n'), QLatin1String("\r\n"));

    const QByteArray bytes = utf8 ? text.toUtf8() : text.toLatin1();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        *error = QStringLiteral("cannot write '%1': %2").arg(path, file.errorString());
        return false;
    }
    if (file.write(bytes) != bytes.size()) {
        *error = QStringLiteral("short write to '%1': %2").arg(path, file.errorString());
        return false;
    }
    if (!file.commit()) {
        *error = QStringLiteral("cannot commit '%1': %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

} // namespace merge
