#include "fixture.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>

GitFixture::GitFixture()
{
    m_dir = new QTemporaryDir();
    m_valid = m_dir->isValid()
              && git({QStringLiteral("init"), QStringLiteral("-q"),
                      QStringLiteral("-b"), QStringLiteral("tgmain")})
              && git({QStringLiteral("config"), QStringLiteral("commit.gpgsign"),
                      QStringLiteral("false")});
}

GitFixture::~GitFixture()
{
    delete m_dir;
}

QString GitFixture::path() const
{
    return m_dir->path();
}

QString GitFixture::filePath(const QString &relative) const
{
    return QDir(m_dir->path()).filePath(relative);
}

QProcessEnvironment GitFixture::blameEnv() const
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    // Hermetic: ignore the user's global/system git configuration.
    env.insert(QStringLiteral("GIT_CONFIG_GLOBAL"), QStringLiteral("/dev/null"));
    env.insert(QStringLiteral("GIT_CONFIG_SYSTEM"), QStringLiteral("/dev/null"));
    env.insert(QStringLiteral("GIT_AUTHOR_NAME"), QStringLiteral("Test Author"));
    env.insert(QStringLiteral("GIT_AUTHOR_EMAIL"), QStringLiteral("test@example.com"));
    env.insert(QStringLiteral("GIT_COMMITTER_NAME"), QStringLiteral("Test Author"));
    env.insert(QStringLiteral("GIT_COMMITTER_EMAIL"), QStringLiteral("test@example.com"));
    return env;
}

bool GitFixture::git(const QStringList &args, QByteArray *stdOut,
                     QByteArray *stdErr) const
{
    QProcess process;
    process.setProgram(QStringLiteral("git"));
    process.setArguments(args);
    process.setWorkingDirectory(m_dir->path());
    process.setProcessEnvironment(blameEnv());
    process.start();
    if (!process.waitForStarted(30000))
        return false;
    if (!process.waitForFinished(30000)) {
        process.kill();
        process.waitForFinished(5000);
        return false;
    }
    if (stdOut)
        *stdOut = process.readAllStandardOutput();
    if (stdErr)
        *stdErr = process.readAllStandardError();
    return process.exitCode() == 0
           && process.exitStatus() == QProcess::NormalExit;
}

void GitFixture::writeFile(const QString &relative, const QByteArray &content)
{
    const QString absolute = filePath(relative);
    QDir().mkpath(QFileInfo(absolute).absolutePath());
    QFile file(absolute);
    file.open(QIODevice::WriteOnly);
    file.write(content);
    file.close();
}

bool GitFixture::removeFile(const QString &relative)
{
    return QFile::remove(filePath(relative));
}

bool GitFixture::add(const QString &relative)
{
    return git({QStringLiteral("add"), QStringLiteral("--"), relative});
}

bool GitFixture::commitAs(const QString &author, const QString &email,
                          const QString &isoDate, const QString &message)
{
    QProcess process;
    process.setProgram(QStringLiteral("git"));
    process.setArguments({QStringLiteral("commit"), QStringLiteral("-q"),
                          QStringLiteral("--no-gpg-sign"),
                          QStringLiteral("-m"), message,
                          QStringLiteral("-a")});
    process.setWorkingDirectory(m_dir->path());
    QProcessEnvironment env = blameEnv();
    env.insert(QStringLiteral("GIT_AUTHOR_NAME"), author);
    env.insert(QStringLiteral("GIT_AUTHOR_EMAIL"), email);
    env.insert(QStringLiteral("GIT_AUTHOR_DATE"), isoDate);
    env.insert(QStringLiteral("GIT_COMMITTER_NAME"), author);
    env.insert(QStringLiteral("GIT_COMMITTER_EMAIL"), email);
    env.insert(QStringLiteral("GIT_COMMITTER_DATE"), isoDate);
    process.setProcessEnvironment(env);
    process.start();
    if (!process.waitForStarted(30000))
        return false;
    if (!process.waitForFinished(30000)) {
        process.kill();
        process.waitForFinished(5000);
        return false;
    }
    return process.exitCode() == 0 && process.exitStatus() == QProcess::NormalExit;
}

void GitFixture::makeConflict(const QString &relative, const QByteArray &base,
                              const QByteArray &ours, const QByteArray &theirs)
{
    writeFile(relative, base);
    add(relative);
    commitAs(QStringLiteral("Base Bot"), QStringLiteral("base@example.com"),
             QStringLiteral("2024-01-01T10:00:00 +0000"),
             QStringLiteral("base version"));

    git({QStringLiteral("checkout"), QStringLiteral("-q"),
         QStringLiteral("-b"), QStringLiteral("side")});
    writeFile(relative, theirs);
    git({QStringLiteral("add"), QStringLiteral("--"), relative});
    commitAs(QStringLiteral("The Bot"), QStringLiteral("the@example.com"),
             QStringLiteral("2024-01-02T10:00:00 +0000"),
             QStringLiteral("side: theirs edit"));

    git({QStringLiteral("checkout"), QStringLiteral("-q"),
         QStringLiteral("tgmain")});
    writeFile(relative, ours);
    git({QStringLiteral("add"), QStringLiteral("--"), relative});
    commitAs(QStringLiteral("Our Bot"), QStringLiteral("our@example.com"),
             QStringLiteral("2024-01-03T10:00:00 +0000"),
             QStringLiteral("main: ours edit"));

    // Conflicting merge: leaves `relative` unmerged (ls-files -u non-empty).
    git({QStringLiteral("merge"), QStringLiteral("side")});
}
