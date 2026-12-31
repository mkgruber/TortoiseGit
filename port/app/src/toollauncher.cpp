#include "toollauncher.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryFile>

#include "gitservice.h"

namespace
{

constexpr auto kTempDirPrefix = "tortoisegit-diffs-";
constexpr auto kJanitorSweepIntervalMs = qint64(24 * 60 * 60 * 1000);   // 1 day

// Removes launcher temp directories of runs that ended long ago (the tools
// are started detached, so the app cannot know when they are done reading;
// the sweep keeps the temp area bounded across runs). Runs once per process.
void sweepOnce()
{
    static bool swept = false;
    if (swept)
        return;
    swept = true;
    const QDir temp = QDir::temp();
    const QDateTime threshold = QDateTime::currentDateTime().addMSecs(-kJanitorSweepIntervalMs);
    const QStringList entries = temp.entryList({QString::fromLatin1(kTempDirPrefix) + "*"},
                                               QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &entry : entries) {
        const QFileInfo info(temp.filePath(entry));
        if (info.lastModified() < threshold)
            QDir(info.absoluteFilePath()).removeRecursively();
    }
}

QString writeConflictStageTempFile(GitService *git, int stage, const QString &path,
                                   const QString &role, QString *error)
{
    const QString dir = ToolLauncher::tempDir();
    if (dir.isEmpty()) {
        if (error)
            *error = QStringLiteral("cannot create the temp directory");
        return QString();
    }
    const QString suffix = QFileInfo(path).suffix();
    const QString pattern = QStringLiteral("%1/merge-%2-XXXXXX%3")
        .arg(dir, role, suffix.isEmpty() ? QString() : QStringLiteral(".") + suffix);
    QTemporaryFile file(pattern);
    file.setAutoRemove(false);
    if (!file.open()) {
        if (error)
            *error = QStringLiteral("cannot create a temp file in '%1'").arg(dir);
        return QString();
    }
    const QString fileName = file.fileName();
    file.close();
    QString extractionError;
    if (!git->extractConflictStage(stage, path, fileName, &extractionError)) {
        QFile::remove(fileName);
        if (error)
            *error = QStringLiteral("cannot extract %1 (stage %2) for '%3': %4")
                .arg(role).arg(stage).arg(path, extractionError);
        return QString();
    }
    return fileName;
}

} // namespace

ToolLauncher::Launch ToolLauncher::blame(const QString &workDir, const QString &file, const QString &rev)
{
    // Section B1 (binding): tortoiseblame <file> [--rev <rev>] -- blame the
    // file at revision <rev> (default HEAD when no --rev is passed).
    Launch launch;
    launch.program = toolPath(QStringLiteral("tortoiseblame"));
    launch.arguments = {file, QStringLiteral("--rev"), rev};
    launch.workingDirectory = workDir;
    return launch;
}

ToolLauncher::Launch ToolLauncher::udiff(const QString &workDir, const QString &diffFile)
{
    // Section 5.3: tortoiseudiff [file|-]. The diff is transported through a
    // temp file (see README): startDetached cannot feed stdin - Qt hands the
    // child a closed pipe, so `tortoiseudiff -` would block/EOF; the file
    // form is within the same contract.
    Launch launch;
    launch.program = toolPath(QStringLiteral("tortoiseudiff"));
    launch.arguments = {diffFile};
    launch.workingDirectory = workDir;
    return launch;
}

ToolLauncher::Launch ToolLauncher::idiff(const QString &workDir, const QString &headFile,
                                         const QString &worktreeFile)
{
    // Section 5.3: tortoiseidiff <left> <right>; the Commit dialog compares
    // the HEAD version with the working-tree file.
    Launch launch;
    launch.program = toolPath(QStringLiteral("tortoiseidiff"));
    launch.arguments = {headFile, worktreeFile};
    launch.workingDirectory = workDir;
    return launch;
}

ToolLauncher::Launch ToolLauncher::merge(const QString &workDir, const QString &baseFile,
                                         const QString &mineFile, const QString &theirsFile,
                                         const QString &mergedFile)
{
    Launch launch;
    launch.program = toolPath(QStringLiteral("tortoisemerge"));
    launch.arguments = {QStringLiteral("--base"), baseFile,
                        QStringLiteral("--mine"), mineFile,
                        QStringLiteral("--theirs"), theirsFile,
                        QStringLiteral("--merged"), mergedFile};
    launch.workingDirectory = workDir;
    return launch;
}

bool ToolLauncher::prepareMerge(GitService *git, const QString &path, Launch *launch, QString *error)
{
    if (error)
        error->clear();
    if (!git || !launch || path.isEmpty()) {
        if (error)
            *error = QStringLiteral("no conflicted path was selected");
        return false;
    }
    *launch = Launch();
    const QString program = toolPath(QStringLiteral("tortoisemerge"));
    if (program.isEmpty()) {
        if (error)
            *error = missingToolMessage(QStringLiteral("tortoisemerge"));
        return false;
    }

    const QString mergedFile = QDir(git->workDir()).absoluteFilePath(path);
    if (!QFileInfo(mergedFile).isFile()) {
        if (error)
            *error = QStringLiteral("the working-tree file '%1' does not exist; use the configured merge tool instead").arg(path);
        return false;
    }

    const QString baseFile = writeConflictStageTempFile(git, 1, path, QStringLiteral("base"), error);
    if (baseFile.isEmpty())
        return false;
    const QString mineFile = writeConflictStageTempFile(git, 2, path, QStringLiteral("mine"), error);
    if (mineFile.isEmpty()) {
        QFile::remove(baseFile);
        return false;
    }
    const QString theirsFile = writeConflictStageTempFile(git, 3, path, QStringLiteral("theirs"), error);
    if (theirsFile.isEmpty()) {
        QFile::remove(baseFile);
        QFile::remove(mineFile);
        return false;
    }

    *launch = merge(git->workDir(), baseFile, mineFile, theirsFile, mergedFile);
    launch->program = program;
    return true;
}

QString ToolLauncher::toolPath(const QString &toolName)
{
    return QStandardPaths::findExecutable(toolName);
}

bool ToolLauncher::startDetached(const Launch &launch)
{
    if (launch.program.isEmpty())
        return false;
    return QProcess::startDetached(launch.program, launch.arguments, launch.workingDirectory);
}

QString ToolLauncher::missingToolMessage(const QString &toolName)
{
    return QStringLiteral("The external tool '%1' could not be started.\n"
                          "Please make sure it is installed and its directory is on PATH.")
        .arg(toolName);
}

QString ToolLauncher::tempDir()
{
    // One directory per application run; the run id keeps concurrent
    // instances from sweeping each other's files.
    sweepOnce();
    const QString dir = QDir::temp().filePath(QStringLiteral("%1%2")
                                                 .arg(QString::fromLatin1(kTempDirPrefix),
                                                      QString::number(QCoreApplication::applicationPid())));
    if (!QDir().mkpath(dir))
        return QString();
    return dir;
}

QString ToolLauncher::writeDiffTempFile(const QString &diffText, QString *error)
{
    const QString dir = tempDir();
    if (dir.isEmpty()) {
        if (error)
            *error = QStringLiteral("cannot create the temp directory");
        return QString();
    }
    QTemporaryFile file(QStringLiteral("%1/diff-XXXXXX.diff").arg(dir));
    file.setAutoRemove(false);
    if (!file.open()) {
        if (error)
            *error = QStringLiteral("cannot create a temp diff file in '%1'").arg(dir);
        return QString();
    }
    if (file.write(diffText.toUtf8()) != diffText.toUtf8().size()) {
        if (error)
            *error = QStringLiteral("short write to '%1'").arg(file.fileName());
        return QString();
    }
    file.close();
    return file.fileName();
}

bool ToolLauncher::isImageFile(const QString &path)
{
    static const QStringList extensions = {QStringLiteral("png"), QStringLiteral("jpg"),
                                           QStringLiteral("jpeg"), QStringLiteral("bmp"),
                                           QStringLiteral("webp"), QStringLiteral("gif")};
    const QString suffix = QFileInfo(path).suffix().toLower();
    return extensions.contains(suffix);
}

QString ToolLauncher::writeRevisionTempFile(GitService *git, const QString &rev,
                                            const QString &path, QString *error)
{
    const QString dir = tempDir();
    if (dir.isEmpty()) {
        if (error)
            *error = QStringLiteral("cannot create the temp directory");
        return QString();
    }
    // Keep the extension so image tools/format detection still works.
    const QString suffix = QFileInfo(path).suffix();
    QTemporaryFile file(QStringLiteral("%1/rev-XXXXXX.%2").arg(dir, suffix));
    file.setAutoRemove(false);
    if (!file.open()) {
        if (error)
            *error = QStringLiteral("cannot create a temp file in '%1'").arg(dir);
        return QString();
    }
    file.close();
    if (!git->extractRevisionFile(rev, path, file.fileName(), error))
        return QString();
    return file.fileName();
}
