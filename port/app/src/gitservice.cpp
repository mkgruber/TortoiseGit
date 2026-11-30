#include "gitservice.h"

#include <QDir>
#include <QFileInfo>

namespace
{

void applyCommonEnvironment(QProcess &process)
{
    // LC_ALL=C keeps git's output format locale-independent for parsing;
    // GIT_TERMINAL_PROMPT=0 makes git fail instead of waiting for credentials
    // (there is no terminal attached to a QProcess).
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    process.setProcessEnvironment(env);
}

// Validating the output matters: with an unborn HEAD, newer gits exit 0 and
// echo "HEAD" instead of failing, so a bare exit-code check is not enough.
bool isFullSha(const QString &value)
{
    if (value.size() != 40)
        return false;
    for (const QChar &c : value) {
        const ushort u = c.unicode();
        if (!((u >= u'0' && u <= u'9') || (u >= u'a' && u <= u'f')))
            return false;
    }
    return true;
}

} // namespace

QString GitService::Result::combinedError() const
{
    if (!started) {
        // stdErr carries the failure reason from runIn() when git could not be started
        return stdErr.trimmed().isEmpty() ? QStringLiteral("failed to start git") : stdErr.trimmed();
    }
    if (timedOut)
        return QStringLiteral("git command timed out");
    QString message = stdErr.trimmed();
    if (message.isEmpty())
        message = QStringLiteral("git exited with code %1").arg(exitCode);
    return message;
}

GitService::GitService(const QString &workDir, QObject *parent)
    : QObject(parent), m_workDir(workDir)
{
    m_async.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_async, &QProcess::readyReadStandardOutput, this, [this]() {
        emit asyncOutput(QString::fromUtf8(m_async.readAllStandardOutput()));
    });
    connect(&m_async, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus status) {
        Result result;
        result.started = true;
        result.exitCode = (status == QProcess::NormalExit) ? exitCode : -1;
        emit asyncFinished(result);
    });
}

GitService::Result GitService::runIn(const QString &dir, const QStringList &args, int timeoutMs)
{
    Result result;
    if (!dir.isEmpty() && !QFileInfo(dir).isDir()) {
        result.stdErr = QStringLiteral("working directory '%1' does not exist").arg(dir);
        return result;
    }

    QProcess process;
    if (!dir.isEmpty())
        process.setWorkingDirectory(dir);
    applyCommonEnvironment(process);

    process.start(QStringLiteral("git"), args);
    if (!process.waitForStarted(5000)) {
        result.stdErr = QStringLiteral("failed to start git (is git installed and on PATH?)");
        return result;
    }
    if (!process.waitForFinished(timeoutMs)) {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(3000);
        }
        result.timedOut = true;
        result.stdErr = QStringLiteral("git %1 timed out").arg(args.value(0));
        return result;
    }

    result.started = true;
    result.exitCode = (process.exitStatus() == QProcess::NormalExit) ? process.exitCode() : -1;
    result.stdOut = QString::fromUtf8(process.readAllStandardOutput());
    result.stdErr = QString::fromUtf8(process.readAllStandardError());
    return result;
}

GitService::Result GitService::run(const QStringList &args, int timeoutMs) const
{
    return runIn(m_workDir, args, timeoutMs);
}

void GitService::report(bool *ok, QString *error, bool value, const QString &message)
{
    if (ok)
        *ok = value;
    if (error)
        *error = value ? QString() : message;
}

// ---- repository -----------------------------------------------------------

bool GitService::isWorktree(QString *toplevelOut) const
{
    if (m_workDir.isEmpty())
        return false;
    const Result r = run({QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel")});
    if (!r.ok())
        return false;
    const QString top = r.stdOut.trimmed();
    if (top.isEmpty())
        return false;
    if (toplevelOut)
        *toplevelOut = top;
    return true;
}

QString GitService::toplevel() const
{
    QString top;
    if (!isWorktree(&top))
        return QString();
    return top;
}

QString GitService::currentBranch() const
{
    // symbolic-ref works on an unborn HEAD too (it just reads .git/HEAD and
    // reports the branch name); `rev-parse --abbrev-ref` is only reliable
    // once HEAD resolves. On a detached HEAD symbolic-ref fails and the
    // fallback reports "HEAD".
    Result r = run({QStringLiteral("symbolic-ref"), QStringLiteral("--short"), QStringLiteral("HEAD")});
    const QString symbolic = r.stdOut.trimmed();
    if (r.ok() && !symbolic.isEmpty())
        return symbolic;
    r = run({QStringLiteral("rev-parse"), QStringLiteral("--abbrev-ref"), QStringLiteral("HEAD")});
    return r.ok() ? r.stdOut.trimmed() : QString();
}

QString GitService::headSha() const
{
    const Result r = run({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});
    const QString sha = r.stdOut.trimmed();
    return (r.ok() && isFullSha(sha)) ? sha : QString();
}

QString GitService::lastCommitMessage() const
{
    const Result r = run({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--pretty=%B")});
    if (!r.ok())
        return QString();
    return r.stdOut;
}

// ---- status / log ---------------------------------------------------------

bool GitService::StatusEntry::conflicted() const
{
    return x == QLatin1Char('U') || y == QLatin1Char('U')
        || (x == QLatin1Char('A') && y == QLatin1Char('A'))
        || (x == QLatin1Char('D') && y == QLatin1Char('D'));
}

QString GitService::StatusEntry::statusText() const
{
    if (untracked())
        return QStringLiteral("Untracked");
    if (conflicted())
        return QStringLiteral("Conflicted");
    const QChar code = staged() ? x : y;
    switch (code.unicode()) {
    case 'A': return QStringLiteral("Added");
    case 'M': return QStringLiteral("Modified");
    case 'D': return QStringLiteral("Deleted");
    case 'R': return QStringLiteral("Renamed");
    case 'C': return QStringLiteral("Copied");
    case 'T': return QStringLiteral("Type changed");
    default:  return QStringLiteral("Changed");
    }
}

QList<GitService::StatusEntry> GitService::status(bool *okOut, QString *errorOut) const
{
    QList<StatusEntry> entries;
    const Result r = run({QStringLiteral("status"), QStringLiteral("--porcelain"), QStringLiteral("-z")});
    if (!r.ok()) {
        report(okOut, errorOut, false, r.combinedError());
        return entries;
    }

    // --porcelain -z: entries are NUL-terminated; renames/copies carry the
    // original path as an extra NUL-terminated token ("XY new\0old\0").
    const QStringList tokens = r.stdOut.split(QChar(u'\0'), Qt::KeepEmptyParts);
    int i = 0;
    while (i < tokens.size()) {
        const QString token = tokens.at(i);
        ++i;
        if (token.isEmpty())
            continue;
        if (token.size() < 3)
            continue;
        StatusEntry entry;
        entry.x = token.at(0);
        entry.y = token.at(1);
        entry.path = token.mid(3);
        if ((entry.x == QLatin1Char('R') || entry.x == QLatin1Char('C')) && i < tokens.size())
            entry.oldPath = tokens.at(i++);
        entries.append(entry);
    }
    report(okOut, errorOut, true, QString());
    return entries;
}

QList<GitService::LogEntry> GitService::log(int maxCount, int skip, bool *okOut, QString *errorOut) const
{
    QList<LogEntry> entries;
    QStringList args{QStringLiteral("log"), QStringLiteral("-z"),
                     QStringLiteral("--decorate=short"), QStringLiteral("--date=iso"),
                     QStringLiteral("--pretty=format:%H%x1f%an%x1f%ad%x1f%d%x1f%s%x1f%b")};
    if (maxCount > 0)
        args << QStringLiteral("-n%1").arg(maxCount);
    if (skip > 0)
        args << QStringLiteral("--skip=%1").arg(skip);

    const Result r = run(args);
    if (!r.ok()) {
        // A repository without any commits is not an error for the log dialog.
        if (r.exitCode == 128 && r.stdErr.contains(QStringLiteral("any commits"))) {
            report(okOut, errorOut, true, QString());
            return entries;
        }
        report(okOut, errorOut, false, r.combinedError());
        return entries;
    }

    // -z separates revisions with NUL; fields inside a revision with \x1f.
    const QStringList records = r.stdOut.split(QChar(u'\0'), Qt::SkipEmptyParts);
    for (const QString &record : records) {
        const QStringList fields = record.split(QChar(u'\x1f'));
        if (fields.size() < 6)
            continue;
        LogEntry entry;
        entry.sha = fields.at(0);
        entry.author = fields.at(1);
        entry.date = fields.at(2);
        QString refs = fields.at(3).trimmed();
        if (refs.startsWith(QLatin1Char('(')) && refs.endsWith(QLatin1Char(')')))
            refs = refs.mid(1, refs.size() - 2);
        entry.refs = refs;
        entry.subject = fields.at(4);
        entry.body = QStringList(fields.mid(5)).join(QChar(u'\x1f')).trimmed();
        entries.append(entry);
    }
    report(okOut, errorOut, true, QString());
    return entries;
}

QString GitService::FileChange::statusText() const
{
    if (status.isEmpty())
        return QStringLiteral("Unknown");
    switch (status.at(0).unicode()) {
    case 'A': return QStringLiteral("Added");
    case 'M': return QStringLiteral("Modified");
    case 'D': return QStringLiteral("Deleted");
    case 'R': return QStringLiteral("Renamed");
    case 'C': return QStringLiteral("Copied");
    case 'T': return QStringLiteral("Type changed");
    default:  return status;
    }
}

QList<GitService::FileChange> GitService::changedFiles(const QString &sha, bool *okOut, QString *errorOut) const
{
    QList<FileChange> changes;
    const Result r = run({QStringLiteral("diff-tree"), QStringLiteral("--no-commit-id"),
                          QStringLiteral("--name-status"), QStringLiteral("-r"),
                          QStringLiteral("--root"), QStringLiteral("-M"), QStringLiteral("-z"), sha});
    if (!r.ok()) {
        report(okOut, errorOut, false, r.combinedError());
        return changes;
    }

    // -z name-status: "status\0path\0"; renames/copies carry two paths in
    // the order "source (old), destination (new)": "R100\0old\0new\0".
    const QStringList tokens = r.stdOut.split(QChar(u'\0'), Qt::KeepEmptyParts);
    int i = 0;
    while (i < tokens.size()) {
        const QString statusToken = tokens.at(i);
        ++i;
        if (statusToken.isEmpty())
            continue;
        FileChange change;
        change.status = statusToken;
        if (i >= tokens.size())
            break;
        if (statusToken.startsWith(QLatin1Char('R')) || statusToken.startsWith(QLatin1Char('C'))) {
            change.oldPath = tokens.at(i++);   // rename/copy source
            if (i >= tokens.size())
                break;
        }
        change.path = tokens.at(i++);
        changes.append(change);
    }
    report(okOut, errorOut, true, QString());
    return changes;
}

// ---- index and commits ----------------------------------------------------

GitService::Result GitService::stage(const QString &path) const
{
    return run({QStringLiteral("add"), QStringLiteral("--"), path});
}

GitService::Result GitService::unstage(const QString &path) const
{
    // Before the first commit HEAD does not exist and `git reset HEAD` is
    // unreliable; `git rm --cached` has the same effect (drop from the index).
    if (!headSha().isEmpty())
        return run({QStringLiteral("reset"), QStringLiteral("-q"), QStringLiteral("HEAD"), QStringLiteral("--"), path});
    return run({QStringLiteral("rm"), QStringLiteral("--cached"), QStringLiteral("-q"), QStringLiteral("--"), path});
}

GitService::Result GitService::commit(const QString &message, bool amend, QString *newSha) const
{
    if (newSha)
        newSha->clear();
    QStringList args{QStringLiteral("commit"), QStringLiteral("-m"), message};
    if (amend)
        args << QStringLiteral("--amend");
    const Result r = run(args);
    if (r.ok() && newSha)
        *newSha = headSha();
    return r;
}

// ---- remotes and streaming operations -------------------------------------

QStringList GitService::remotes(bool *okOut, QString *errorOut) const
{
    const Result r = run({QStringLiteral("remote")});
    if (!r.ok()) {
        report(okOut, errorOut, false, r.combinedError());
        return {};
    }
    report(okOut, errorOut, true, QString());
    QStringList names;
    const QStringList lines = r.stdOut.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines)
        names.append(line.trimmed());
    return names;
}

void GitService::runAsync(const QStringList &args)
{
    if (m_async.state() != QProcess::NotRunning)
        return;
    if (!m_workDir.isEmpty())
        m_async.setWorkingDirectory(m_workDir);
    applyCommonEnvironment(m_async);
    m_async.start(QStringLiteral("git"), args);
}

// ---- configuration --------------------------------------------------------

QString GitService::configGet(const QString &key, bool *found) const
{
    if (found)
        *found = false;
    const Result r = run({QStringLiteral("config"), QStringLiteral("--get"), key});
    if (!r.ok())
        return QString();
    if (found)
        *found = true;
    return r.stdOut.trimmed();
}

GitService::Result GitService::configSet(const QString &key, const QString &value) const
{
    return run({QStringLiteral("config"), key, value});
}

GitService::Result GitService::configUnset(const QString &key) const
{
    Result r = run({QStringLiteral("config"), QStringLiteral("--unset"), key});
    if (r.started && !r.timedOut && r.exitCode == 5) {
        // exit code 5: the key was not set; that is what we wanted anyway
        r.exitCode = 0;
        r.stdErr.clear();
    }
    return r;
}

QList<GitService::ConfigEntry> GitService::configList(bool *okOut, QString *errorOut) const
{
    QList<ConfigEntry> entries;
    const Result r = run({QStringLiteral("config"), QStringLiteral("--list")});
    if (!r.ok()) {
        report(okOut, errorOut, false, r.combinedError());
        return entries;
    }
    const QStringList lines = r.stdOut.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        ConfigEntry entry;
        entry.key = line.left(eq);
        entry.value = line.mid(eq + 1);
        entries.append(entry);
    }
    report(okOut, errorOut, true, QString());
    return entries;
}

// ---- revision actions -----------------------------------------------------

GitService::Result GitService::createBranch(const QString &name, const QString &sha) const
{
    return run({QStringLiteral("branch"), name, sha});
}

GitService::Result GitService::switchToRevision(const QString &sha) const
{
    return run({QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("--detach"), sha});
}
