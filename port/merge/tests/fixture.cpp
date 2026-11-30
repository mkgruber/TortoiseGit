// MergeFixture implementation — see fixture.h.

#include "fixture.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QtGlobal>

MergeFixture::MergeFixture()
    : m_dir(new QTemporaryDir)
{
}

MergeFixture::~MergeFixture()
{
    delete m_dir;
}

bool MergeFixture::isValid() const
{
    return m_dir->isValid();
}

QString MergeFixture::dirPath() const
{
    return m_dir->path();
}

QString MergeFixture::filePath(const QString &name) const
{
    return m_dir->filePath(name);
}

QString MergeFixture::writeFile(const QString &name, const QByteArray &bytes)
{
    const QString path = filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        qFatal("MergeFixture: cannot create '%s'", qPrintable(path));
    if (file.write(bytes) != bytes.size())
        qFatal("MergeFixture: short write to '%s'", qPrintable(path));
    file.close();
    return path;
}

QString MergeFixture::writeLines(const QString &name, const QStringList &lines,
                                bool crlf)
{
    const QString joined =
        lines.join(QLatin1String(crlf ? "\r\n" : "\n"));
    const QByteArray bytes = (joined + (crlf ? QLatin1String("\r\n") : QLatin1String("\n")))
                                 .toUtf8();
    return writeFile(name, bytes);
}

QByteArray MergeFixture::readFileBytes(const QString &name)
{
    QFile file(filePath(name));
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray();
    return file.readAll();
}

bool MergeFixture::fileExists(const QString &name)
{
    return QFileInfo::exists(filePath(name));
}

bool MergeFixture::gitAvailable()
{
    QProcess process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("GIT_CONFIG_GLOBAL"), QStringLiteral("/dev/null"));
    env.insert(QStringLiteral("GIT_CONFIG_SYSTEM"), QStringLiteral("/dev/null"));
    process.setProcessEnvironment(env);
    process.start(QStringLiteral("git"), {QStringLiteral("--version")});
    return process.waitForStarted(5000) && process.waitForFinished(5000)
        && process.exitCode() == 0;
}

MergeFixture::ProcResult MergeFixture::runBin(const QStringList &arguments,
                                              const QString &workDir,
                                              const QStringList &extraEnv,
                                              int timeoutMs)
{
    QProcess process;
    process.setProgram(QStringLiteral(TORTOISEMERGE_BIN_PATH));
    process.setArguments(arguments);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
    env.insert(QStringLiteral("GIT_CONFIG_GLOBAL"), QStringLiteral("/dev/null"));
    env.insert(QStringLiteral("GIT_CONFIG_SYSTEM"), QStringLiteral("/dev/null"));
    for (const QString &entry : extraEnv)
        env.insert(entry.section(QLatin1Char('='), 0, 0),
                   entry.section(QLatin1Char('='), 1));
    process.setProcessEnvironment(env);
    if (!workDir.isEmpty())
        process.setWorkingDirectory(workDir);

    ProcResult result;
    process.start();
    result.started = process.waitForStarted(10000);
    if (!result.started)
        return result;
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(5000);
        result.exitCode = -1;
    } else {
        result.exitCode = process.exitCode();
    }
    result.stdOut = QString::fromUtf8(process.readAllStandardOutput());
    result.stdErr = QString::fromUtf8(process.readAllStandardError());
    return result;
}
