#include "gitblamerunner.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>

namespace blame {

QString BlameRunner::gitExecutable()
{
    const QByteArray custom = qgetenv("TORTOISEBLAME_GIT");
    if (!custom.isEmpty())
        return QString::fromLocal8Bit(custom);
    return QStringLiteral("git");
}

bool BlameRunner::runGit(const QStringList &args, const QString &workDir,
                         int timeoutMs, QByteArray *stdOut, QByteArray *stdErr,
                         int *exitCode)
{
    QProcess process;
    process.setProgram(gitExecutable());
    process.setArguments(QStringList{QStringLiteral("-C"), workDir} + args);
    process.start();
    if (!process.waitForStarted(timeoutMs)) {
        if (exitCode)
            *exitCode = -1;
        if (stdErr)
            *stdErr = QStringLiteral("failed to start git").toLocal8Bit();
        return false;
    }
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(5000);
        if (exitCode)
            *exitCode = -1;
        if (stdErr)
            *stdErr = QStringLiteral("git did not finish in time").toLocal8Bit();
        return false;
    }
    if (stdOut)
        *stdOut = process.readAllStandardOutput();
    if (stdErr)
        *stdErr = process.readAllStandardError();
    const int code = process.exitCode();
    if (exitCode)
        *exitCode = code;
    return code == 0 && process.exitStatus() == QProcess::NormalExit;
}

bool BlameRunner::isUnmerged(const QString &repoRoot, const QString &relativePath)
{
    QByteArray out;
    if (!runGit({QStringLiteral("ls-files"), QStringLiteral("-u"), QStringLiteral("--"),
                    relativePath},
                repoRoot, GitTimeoutMs, &out))
        return false;
    return !out.trimmed().isEmpty();
}

static QString firstLine(const QByteArray &raw)
{
    const QByteArray trimmed = raw.trimmed();
    const int nl = trimmed.indexOf('\n');
    return QString::fromLocal8Bit(nl < 0 ? trimmed : trimmed.left(nl));
}

bool BlameRunner::blameFile(const QString &file, const QString &revSpec,
                            BlameResult *result, BlameError *error)
{
    if (error)
        error->code = BlameError::None;
    const QString rev = revSpec.isEmpty() ? QStringLiteral("HEAD") : revSpec;
    const QString absolute = QFileInfo(file).absoluteFilePath();

    // Find the enclosing repository (searching from the file's directory;
    // the file itself may be missing from the worktree).
    const QString startDir = QFileInfo(absolute).absolutePath();
    QByteArray rootOut, rootErr;
    int rootRc = -1;
    if (!runGit({QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel")},
                startDir, GitTimeoutMs, &rootOut, &rootErr, &rootRc)) {
        if (error) {
            error->code = BlameError::NotARepository;
            error->message = QStringLiteral("'%1' is not inside a git repository (%2)")
                                 .arg(file, firstLine(rootErr));
        }
        return false;
    }
    const QString repoRoot = QString::fromLocal8Bit(rootOut).trimmed();
    const QString relativePath =
        QDir(repoRoot).relativeFilePath(absolute);

    // The §B1 unmerged rule: no explicit rev + conflicted file at HEAD →
    // refuse with a clear message (git itself would happily blame the
    // conflict markers as "Not Committed Yet", which would be misleading).
    if (revSpec.isEmpty() && isUnmerged(repoRoot, relativePath)) {
        if (error) {
            error->code = BlameError::UnmergedAtHead;
            error->message = QStringLiteral(
                                 "\"%1\" is unmerged at HEAD (unresolved merge conflict). "
                                 "Resolve the conflict first, or blame a specific revision "
                                 "with --rev <rev>.")
                                 .arg(relativePath);
        }
        return false;
    }

    QByteArray porcelain, blameErr;
    if (!runGit({QStringLiteral("blame"), QStringLiteral("--porcelain"), rev,
                    QStringLiteral("--"), relativePath},
                repoRoot, BlameTimeoutMs, &porcelain, &blameErr)) {
        if (error) {
            error->code = BlameError::BlameFailed;
            error->message = QStringLiteral("git blame failed for '%1' at %2: %3")
                                 .arg(relativePath, rev, firstLine(blameErr));
        }
        return false;
    }

    QByteArray countOut;
    int revisionCount = 0;
    if (runGit({QStringLiteral("rev-list"), QStringLiteral("--count"), rev,
                   QStringLiteral("--"), relativePath},
               repoRoot, GitTimeoutMs, &countOut)) {
        revisionCount = QString::fromLocal8Bit(countOut).trimmed().toInt();
    }

    if (result) {
        result->model = BlameModel::parse(porcelain);
        result->repoRoot = repoRoot;
        result->relativePath = relativePath;
        result->rev = rev;
        result->revisionCount = revisionCount;
    }
    return true;
}

} // namespace blame
