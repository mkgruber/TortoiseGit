#include "gitservice.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>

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

// Runs an arbitrary external program (git, or tar for the "directory" export
// format) in the given directory. Same Result semantics as GitService::run().
GitService::Result runProcess(const QString &program, const QString &dir,
                              const QStringList &args, int timeoutMs)
{
    GitService::Result result;
    if (!dir.isEmpty() && !QFileInfo(dir).isDir()) {
        result.stdErr = QStringLiteral("working directory '%1' does not exist").arg(dir);
        return result;
    }

    QProcess process;
    if (!dir.isEmpty())
        process.setWorkingDirectory(dir);
    applyCommonEnvironment(process);

    process.start(program, args);
    if (!process.waitForStarted(5000)) {
        result.stdErr = QStringLiteral("failed to start %1 (is it installed and on PATH?)").arg(program);
        return result;
    }
    if (!process.waitForFinished(timeoutMs)) {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(3000);
        }
        result.timedOut = true;
        result.stdErr = QStringLiteral("%1 %2 timed out").arg(program, args.value(0));
        return result;
    }

    result.started = true;
    result.exitCode = (process.exitStatus() == QProcess::NormalExit) ? process.exitCode() : -1;
    result.stdOut = QString::fromUtf8(process.readAllStandardOutput());
    result.stdErr = QString::fromUtf8(process.readAllStandardError());
    return result;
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
    return runProcess(QStringLiteral("git"), dir, args, timeoutMs);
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

QList<GitService::GraphCommit> GitService::graphCommits(int maxCount, bool *okOut, QString *errorOut) const
{
    QList<GraphCommit> commits;
    // --topo-order guarantees children before parents (the plain log order is
    // only date-sorted, which the lane layout cannot handle), --all shows the
    // whole repository like the upstream revision graph.
    QStringList args{QStringLiteral("log"), QStringLiteral("--all"), QStringLiteral("-z"),
                     QStringLiteral("--topo-order"), QStringLiteral("--decorate=short"),
                     QStringLiteral("--date=iso"),
                     QStringLiteral("--pretty=format:%H%x1f%P%x1f%an%x1f%ad%x1f%d%x1f%s%x1f%b")};
    if (maxCount > 0)
        args << QStringLiteral("-n%1").arg(maxCount);
    const Result r = run(args);
    if (!r.ok()) {
        // A repository without any commits is not an error for the graph.
        if (r.exitCode == 128 && r.stdErr.contains(QStringLiteral("any commits"))) {
            report(okOut, errorOut, true, QString());
            return commits;
        }
        report(okOut, errorOut, false, r.combinedError());
        return commits;
    }

    const QStringList records = r.stdOut.split(QChar(u'\0'), Qt::SkipEmptyParts);
    for (const QString &record : records) {
        const QStringList fields = record.split(QChar(u'\x1f'));
        if (fields.size() < 6)
            continue;
        GraphCommit commit;
        commit.sha = fields.at(0);
        commit.parents = fields.at(1).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        commit.author = fields.at(2);
        commit.date = fields.at(3);
        QString refs = fields.at(4).trimmed();
        if (refs.startsWith(QLatin1Char('(')) && refs.endsWith(QLatin1Char(')')))
            refs = refs.mid(1, refs.size() - 2);
        commit.refs = refs;
        commit.subject = fields.at(5);
        commit.body = QStringList(fields.mid(6)).join(QChar(u'\x1f')).trimmed();
        commits.append(commit);
    }
    report(okOut, errorOut, true, QString());
    return commits;
}

QString GitService::revisionDiff(const QString &sha, const QString &path, bool *okOut, QString *errorOut) const
{
    QStringList args;
    if (run({QStringLiteral("rev-parse"), QStringLiteral("--verify"),
             QStringLiteral("%1^").arg(sha)}).ok()) {
        args = {QStringLiteral("diff"), QStringLiteral("--no-color"),
                QStringLiteral("%1^").arg(sha), sha};
    } else {
        // Root commit: no parent; diff against the empty tree.
        args = {QStringLiteral("diff-tree"), QStringLiteral("-p"), QStringLiteral("--root"),
                QStringLiteral("--no-commit-id"), QStringLiteral("--no-color"), sha};
    }
    if (!path.isEmpty())
        args << QStringLiteral("--") << path;
    const Result r = run(args);
    if (!r.ok()) {
        report(okOut, errorOut, false, r.combinedError());
        return QString();
    }
    report(okOut, errorOut, true, QString());
    return r.stdOut;
}

QString GitService::pathDiff(const QString &path, bool staged, bool *okOut, QString *errorOut) const
{
    // Untracked files are not in the index; diff against the empty side so
    // the diff shows the content that would be added (exit code 1 == differs).
    QStringList args{QStringLiteral("diff"), QStringLiteral("--no-color")};
    if (staged) {
        args << QStringLiteral("--cached");
    } else if (!fileExistsInRevision(QStringLiteral("HEAD"), path)) {
        args = {QStringLiteral("diff"), QStringLiteral("--no-color"), QStringLiteral("--no-index"),
                QStringLiteral("--"), QStringLiteral("/dev/null"), path};
        const Result untracked = run(args);
        if (untracked.ok() || untracked.exitCode == 1) {
            report(okOut, errorOut, true, QString());
            return untracked.stdOut;
        }
        report(okOut, errorOut, false, untracked.combinedError());
        return QString();
    }
    args << QStringLiteral("--") << path;
    const Result r = run(args);
    if (!r.ok()) {
        report(okOut, errorOut, false, r.combinedError());
        return QString();
    }
    report(okOut, errorOut, true, QString());
    return r.stdOut;
}

bool GitService::fileExistsInRevision(const QString &rev, const QString &path) const
{
    // cat-file -e prints nothing and exits 0 when the object exists.
    const Result r = run({QStringLiteral("cat-file"), QStringLiteral("-e"),
                          QStringLiteral("%1:%2").arg(rev, path)});
    return r.ok();
}

bool GitService::extractRevisionFile(const QString &rev, const QString &path, const QString &targetPath,
                                    QString *errorOut) const
{
    // `git show <rev>:<path>` writes the raw bytes; Result::stdOut is a
    // QString (UTF-8 lossy), so the process is run with byte output here.
    QProcess process;
    if (!m_workDir.isEmpty())
        process.setWorkingDirectory(m_workDir);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    process.setProcessEnvironment(env);
    process.start(QStringLiteral("git"), {QStringLiteral("show"),
                                         QStringLiteral("%1:%2").arg(rev, path)});
    if (!process.waitForStarted(5000) || !process.waitForFinished(DefaultTimeoutMs)) {
        if (errorOut)
            *errorOut = QStringLiteral("failed to run git show %1:%2").arg(rev, path);
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        if (errorOut)
            *errorOut = QString::fromUtf8(process.readAllStandardError()).trimmed();
        return false;
    }
    QFile target(targetPath);
    if (!target.open(QIODevice::WriteOnly)) {
        if (errorOut)
            *errorOut = QStringLiteral("cannot write '%1'").arg(targetPath);
        return false;
    }
    const QByteArray content = process.readAllStandardOutput();
    if (target.write(content) != content.size()) {
        if (errorOut)
            *errorOut = QStringLiteral("short write to '%1'").arg(targetPath);
        return false;
    }
    return true;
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


// ---- refs (switch / merge / rebase pickers) --------------------------------

QString GitService::CleanItem::groupText() const
{
    switch (kind) {
    case UntrackedFile: return QStringLiteral("Untracked files");
    case UntrackedDir:  return QStringLiteral("Untracked directories");
    case IgnoredEntry:  return QStringLiteral("Ignored files");
    }
    return QStringLiteral("Untracked files");
}

// Parses for-each-ref output: one record per line, fields separated by %09
// (tab). Ref names cannot contain tabs or newlines (git refname rules); the
// subject is always the LAST field, so a tab inside a subject only splits
// that field — the consumers re-join it.
namespace
{

QList<QStringList> parseForEachRef(const GitService::Result &r)
{
    QList<QStringList> records;
    const QStringList lines = r.stdOut.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines)
        records.append(line.split(QChar(u'\t')));
    return records;
}

// The fields after `first` belong to the (tab-containing) last field.
QString tailJoined(const QStringList &fields, int first)
{
    if (fields.size() <= first)
        return QString();
    return QStringList(fields.mid(first)).join(QChar(u'\t'));
}

} // namespace

QList<GitService::RefInfo> GitService::refs(bool *okOut, QString *errorOut) const
{
    QList<RefInfo> result;
    const Result local = run({QStringLiteral("for-each-ref"),
                               QStringLiteral("refs/heads"),
                               QStringLiteral("--format=%(refname:short)%09%(HEAD)%09%(upstream:short)%09%(contents:subject)")});
    const Result remote = run({QStringLiteral("for-each-ref"),
                                QStringLiteral("refs/remotes"),
                                QStringLiteral("--format=%(refname:short)%09%(contents:subject)")});
    const Result tag = run({QStringLiteral("for-each-ref"),
                            QStringLiteral("refs/tags"),
                            QStringLiteral("--format=%(refname:short)%09%(contents:subject)")});
    if (!local.ok() || !remote.ok() || !tag.ok()) {
        const Result &failed = !local.ok() ? local : (!remote.ok() ? remote : tag);
        report(okOut, errorOut, false, failed.combinedError());
        return result;
    }

    for (const QStringList &fields : parseForEachRef(local)) {
        if (fields.size() < 4)
            continue;
        RefInfo info;
        info.name = fields.at(0);
        info.type = QStringLiteral("branch");
        info.current = fields.at(1) == QLatin1String("*");
        info.upstream = fields.at(2);
        info.subject = tailJoined(fields, 3);
        result.append(info);
    }
    for (const QStringList &fields : parseForEachRef(remote)) {
        if (fields.size() < 2)
            continue;
        const QString &name = fields.at(0);
        // Skip symbolic remote HEAD placeholders like "origin/HEAD".
        if (name.endsWith(QLatin1String("/HEAD")))
            continue;
        RefInfo info;
        info.name = name;
        info.type = QStringLiteral("remote");
        info.subject = tailJoined(fields, 1);
        result.append(info);
    }
    for (const QStringList &fields : parseForEachRef(tag)) {
        if (fields.size() < 2)
            continue;
        RefInfo info;
        info.name = fields.at(0);
        info.type = QStringLiteral("tag");
        info.subject = tailJoined(fields, 1);
        result.append(info);
    }
    report(okOut, errorOut, true, QString());
    return result;
}

// ---- clone ------------------------------------------------------------------

QStringList GitService::cloneArgs(const QString &url, const QString &targetDir, bool recursive)
{
    // --progress: git only reports progress on a terminal otherwise, and the
    // Clone dialog streams the output through a pipe.
    QStringList args{QStringLiteral("clone"), QStringLiteral("--progress")};
    if (recursive)
        args << QStringLiteral("--recursive");
    args << url;
    if (!targetDir.trimmed().isEmpty())
        args << targetDir.trimmed();
    return args;
}

GitService::Result GitService::clone(const QString &url, const QString &targetDir, bool recursive) const
{
    if (url.trimmed().isEmpty()) {
        Result result;
        result.started = true;
        result.exitCode = 1;
        result.stdErr = QStringLiteral("no clone URL given");
        return result;
    }
    return run(cloneArgs(url, targetDir, recursive));
}

// ---- switch / dirty-state guard ---------------------------------------------

bool GitService::isDirty(bool *okOut, QString *errorOut) const
{
    bool ok = false;
    QString error;
    const QList<StatusEntry> entries = status(&ok, &error);
    if (!ok) {
        report(okOut, errorOut, false, error);
        return false;
    }
    report(okOut, errorOut, true, QString());
    for (const StatusEntry &entry : entries) {
        // Untracked files never block a checkout; tracked changes do.
        if (!entry.untracked() && (entry.staged() || entry.hasWorktreeChanges()))
            return true;
    }
    return false;
}

GitService::Result GitService::switchBranch(const QString &name) const
{
    return run({QStringLiteral("checkout"), name});
}

GitService::Result GitService::createTrackingBranch(const QString &remoteRef) const
{
    // "origin/feature" -> local "feature" tracking "origin/feature"; git
    // refuses when the local branch already exists (the error is surfaced).
    const int slash = remoteRef.indexOf(QLatin1Char('/'));
    const QString localName = slash > 0 ? remoteRef.mid(slash + 1) : remoteRef;
    return run({QStringLiteral("checkout"), QStringLiteral("-b"), localName,
                QStringLiteral("--track"), remoteRef});
}

// ---- merge -------------------------------------------------------------------

QStringList GitService::mergeArgs(const QString &ref, MergeStrategy strategy)
{
    QStringList args{QStringLiteral("merge")};
    switch (strategy) {
    case MergeStrategy::FastForwardOnly:  args << QStringLiteral("--ff-only"); break;
    case MergeStrategy::NoFastForward:    args << QStringLiteral("--no-ff"); break;
    case MergeStrategy::Squash:           args << QStringLiteral("--squash"); break;
    case MergeStrategy::Default:          break;
    }
    args << ref;
    return args;
}

GitService::Result GitService::merge(const QString &ref, MergeStrategy strategy) const
{
    return run(mergeArgs(ref, strategy));
}

QList<GitService::StatusEntry> GitService::unmergedFiles(bool *okOut, QString *errorOut) const
{
    QList<StatusEntry> unmerged;
    bool ok = false;
    QString error;
    const QList<StatusEntry> entries = status(&ok, &error);
    if (!ok) {
        report(okOut, errorOut, false, error);
        return unmerged;
    }
    report(okOut, errorOut, true, QString());
    for (const StatusEntry &entry : entries) {
        if (entry.conflicted())
            unmerged.append(entry);
    }
    return unmerged;
}

bool GitService::mergeInProgress() const
{
    // MERGE_HEAD resolves only while a merge is in progress; -q --verify
    // prints nothing and exits non-zero otherwise.
    return run({QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                QStringLiteral("MERGE_HEAD")}).ok();
}

GitService::Result GitService::mergeAbort() const
{
    return run({QStringLiteral("merge"), QStringLiteral("--abort")});
}

// ---- rebase ------------------------------------------------------------------

GitService::Result GitService::rebase(const QString &ontoRef) const
{
    return run({QStringLiteral("rebase"), ontoRef});
}

GitService::Result GitService::rebaseAbort() const
{
    return run({QStringLiteral("rebase"), QStringLiteral("--abort")});
}

bool GitService::rebaseInProgress() const
{
    // The state directories only exist while a rebase runs or is stopped.
    const QString dir = gitDir();
    if (dir.isEmpty())
        return false;
    return QFileInfo::exists(dir + QStringLiteral("/rebase-merge"))
        || QFileInfo::exists(dir + QStringLiteral("/rebase-apply"));
}

QString GitService::gitDir() const
{
    const Result r = run({QStringLiteral("rev-parse"), QStringLiteral("--absolute-git-dir")});
    return r.ok() ? r.stdOut.trimmed() : QString();
}

// ---- revert selected paths ----------------------------------------------------

GitService::Result GitService::revertPaths(const QStringList &paths, const QString &sourceRev) const
{
    if (paths.isEmpty()) {
        Result result;
        result.started = true;
        result.exitCode = 1;
        result.stdErr = QStringLiteral("no paths selected");
        return result;
    }
    QStringList args{QStringLiteral("restore"), QStringLiteral("--worktree"), QStringLiteral("--staged")};
    if (!sourceRev.trimmed().isEmpty())
        args << QStringLiteral("--source=%1").arg(sourceRev.trimmed());
    args << QStringLiteral("--");
    for (const QString &path : paths)
        args << path;
    return run(args);
}

// ---- cleanup (git clean) ------------------------------------------------------

QList<GitService::CleanItem> GitService::cleanPreview(bool *okOut, QString *errorOut) const
{
    QList<CleanItem> items;
    // -n: dry run, -d: recurse into untracked directories. Without -x only
    // non-ignored untracked paths are listed; -X lists only ignored ones.
    const Result untracked = run({QStringLiteral("clean"), QStringLiteral("-n"), QStringLiteral("-d")});
    const Result ignored = run({QStringLiteral("clean"), QStringLiteral("-n"), QStringLiteral("-d"), QStringLiteral("-X")});
    if (!untracked.ok() || !ignored.ok()) {
        const Result &failed = !untracked.ok() ? untracked : ignored;
        report(okOut, errorOut, false, failed.combinedError());
        return items;
    }

    auto parse = [&items](const QString &output, CleanItem::Kind dirKind, CleanItem::Kind fileKind) {
        const QStringList lines = output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (QString line : lines) {
            if (!line.startsWith(QLatin1String("Would remove ")))
                continue;
            line.remove(0, QString::fromLatin1("Would remove ").size());
            if (line.isEmpty())
                continue;
            CleanItem item;
            item.path = line;
            item.kind = line.endsWith(QLatin1Char('/')) ? dirKind : fileKind;
            items.append(item);
        }
    };
    parse(untracked.stdOut, CleanItem::UntrackedDir, CleanItem::UntrackedFile);
    parse(ignored.stdOut, CleanItem::IgnoredEntry, CleanItem::IgnoredEntry);
    report(okOut, errorOut, true, QString());
    return items;
}

GitService::Result GitService::clean(const QStringList &paths, bool includeIgnored) const
{
    if (paths.isEmpty()) {
        Result result;
        result.started = true;
        result.exitCode = 1;
        result.stdErr = QStringLiteral("no paths selected");
        return result;
    }
    // -d recurses into untracked directories, -X restricts to ignored paths.
    // The double -f matches the upstream Clean dialog: it also removes
    // untracked directories that contain nested git repositories.
    QStringList args{QStringLiteral("clean"), QStringLiteral("-f"), QStringLiteral("-f"),
                     QStringLiteral("-d")};
    if (includeIgnored)
        args << QStringLiteral("-X");
    args << QStringLiteral("--");
    for (const QString &path : paths)
        args << path;
    return run(args);
}

// ---- conflict resolution -------------------------------------------------------

QStringList GitService::mergetoolArgs(const QString &path)
{
    return {QStringLiteral("mergetool"), QStringLiteral("--no-prompt"), QStringLiteral("--"), path};
}

GitService::Result GitService::mergetoolSync(const QString &path) const
{
    // Long timeout: interactive merge tools can take a while; the dialog
    // uses the async variant instead of blocking the UI.
    return run(mergetoolArgs(path), 10 * DefaultTimeoutMs);
}

void GitService::mergetoolAsync(const QString &path)
{
    runAsync(mergetoolArgs(path));
}

// ---- tags -----------------------------------------------------------------------

QList<GitService::TagInfo> GitService::tags(bool *okOut, QString *errorOut) const
{
    QList<TagInfo> result;
    // objecttype is "tag" for annotated tags, "commit" for lightweight ones;
    // *objectname dereferences to the commit for annotated tags. The subject
    // is the last field so a tab inside it cannot corrupt the others.
    const Result r = run({QStringLiteral("for-each-ref"),
                           QStringLiteral("--sort=refname"), QStringLiteral("refs/tags"),
                           QStringLiteral("--format=%(refname:short)%09%(objectname)%09%(objecttype)%09"
                                          "%(*objectname)%09%(contents:subject)")});
    if (!r.ok()) {
        report(okOut, errorOut, false, r.combinedError());
        return result;
    }
    for (const QStringList &fields : parseForEachRef(r)) {
        if (fields.size() < 5)
            continue;
        TagInfo info;
        info.name = fields.at(0);
        info.sha = fields.at(1);
        info.annotated = fields.at(2) == QLatin1String("tag");
        info.target = info.annotated ? fields.at(3) : info.sha;
        info.subject = tailJoined(fields, 4);
        result.append(info);
    }
    report(okOut, errorOut, true, QString());
    return result;
}

GitService::Result GitService::createTag(const QString &name, const QString &rev, const QString &message) const
{
    if (name.trimmed().isEmpty()) {
        Result result;
        result.started = true;
        result.exitCode = 1;
        result.stdErr = QStringLiteral("no tag name given");
        return result;
    }
    QStringList args{QStringLiteral("tag")};
    if (!message.trimmed().isEmpty())
        args << QStringLiteral("-a") << QStringLiteral("-m") << message;
    args << name.trimmed();
    if (!rev.trimmed().isEmpty())
        args << rev.trimmed();
    return run(args);
}

GitService::Result GitService::deleteTag(const QString &name) const
{
    return run({QStringLiteral("tag"), QStringLiteral("-d"), name});
}

// ---- stash -------------------------------------------------------------------------

QList<GitService::StashInfo> GitService::stashList(bool *okOut, QString *errorOut) const
{
    QList<StashInfo> result;
    const Result r = run({QStringLiteral("stash"), QStringLiteral("list"),
                           QStringLiteral("--format=%H%x09%s")});
    if (!r.ok()) {
        report(okOut, errorOut, false, r.combinedError());
        return result;
    }
    const QStringList lines = r.stdOut.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    int index = 0;
    for (const QString &line : lines) {
        const int tab = line.indexOf(QLatin1Char('\t'));
        if (tab <= 0)
            continue;
        StashInfo info;
        info.index = index;
        info.sha = line.left(tab);
        info.subject = line.mid(tab + 1);
        // Subjects read "On <branch>: msg" or "WIP on <branch>: <sha> msg".
        for (const QString &prefix : {QStringLiteral("On "), QStringLiteral("WIP on ")}) {
            if (info.subject.startsWith(prefix)) {
                const int colon = info.subject.indexOf(QLatin1Char(':'));
                if (colon > static_cast<int>(prefix.size())) {
                    info.branch = info.subject.mid(prefix.size(), colon - prefix.size());
                    break;
                }
            }
        }
        result.append(info);
        ++index;
    }
    report(okOut, errorOut, true, QString());
    return result;
}

namespace
{

QString stashRef(int index)
{
    return QStringLiteral("stash@{%1}").arg(index);
}

} // namespace

GitService::Result GitService::stashSave(const QString &message, bool keepIndex, bool includeUntracked) const
{
    // `git stash push` with no local changes exits non-zero ("No local changes
    // to save"); the message is surfaced by the callers.
    QStringList args{QStringLiteral("stash"), QStringLiteral("push")};
    if (keepIndex)
        args << QStringLiteral("--keep-index");
    if (includeUntracked)
        args << QStringLiteral("--include-untracked");
    if (!message.trimmed().isEmpty())
        args << QStringLiteral("--message") << message;
    return run(args);
}

GitService::Result GitService::stashApply(int index) const
{
    return run({QStringLiteral("stash"), QStringLiteral("apply"), stashRef(index)});
}

GitService::Result GitService::stashPop(int index) const
{
    return run({QStringLiteral("stash"), QStringLiteral("pop"), stashRef(index)});
}

GitService::Result GitService::stashDrop(int index) const
{
    return run({QStringLiteral("stash"), QStringLiteral("drop"), stashRef(index)});
}

// ---- rename (git mv) -----------------------------------------------------------------

GitService::Result GitService::move(const QString &from, const QString &to) const
{
    if (from.trimmed().isEmpty() || to.trimmed().isEmpty()) {
        Result result;
        result.started = true;
        result.exitCode = 1;
        result.stdErr = QStringLiteral("source and target paths are required");
        return result;
    }
    return run({QStringLiteral("mv"), from.trimmed(), to.trimmed()});
}

// ---- ignore ----------------------------------------------------------------------------

GitService::Result GitService::ignore(const QString &pattern, IgnoreTarget target) const
{
    Result result;
    result.started = true;
    if (pattern.trimmed().isEmpty()) {
        result.exitCode = 1;
        result.stdErr = QStringLiteral("no ignore pattern given");
        return result;
    }
    const QString top = toplevel();
    if (top.isEmpty()) {
        result.exitCode = 1;
        result.stdErr = QStringLiteral("not inside a git working tree");
        return result;
    }

    QString filePath;
    if (target == IgnoreTarget::Repo) {
        filePath = top + QStringLiteral("/.gitignore");
    } else {
        const QString dir = gitDir();
        if (dir.isEmpty()) {
            result.exitCode = 1;
            result.stdErr = QStringLiteral("could not locate the git directory");
            return result;
        }
        if (!QDir(dir).mkpath(QStringLiteral("info"))) {
            result.exitCode = 1;
            result.stdErr = QStringLiteral("could not create '%1/info'").arg(dir);
            return result;
        }
        filePath = dir + QStringLiteral("/info/exclude");
    }

    QFile file(filePath);
    if (!file.open(QIODevice::Append | QIODevice::Text)) {
        result.exitCode = 1;
        result.stdErr = QStringLiteral("could not open '%1' for writing").arg(filePath);
        return result;
    }
    // Append the pattern on its own line; a missing newline is added first so
    // existing lines never get merged.
    if (file.size() > 0) {
        const QByteArray tail = file.readAll().right(1);
        if (tail != QByteArrayLiteral("\n"))
            file.write("\n");
    }
    file.write(pattern.trimmed().toUtf8());
    file.write("\n");
    file.close();
    result.exitCode = 0;
    return result;
}

bool GitService::patternMatchesPath(const QString &pattern, const QString &path)
{
    if (pattern.trimmed().isEmpty() || path.trimmed().isEmpty())
        return false;

    QString p = pattern.trimmed();
    QString candidate = path;
    if (candidate.startsWith(QLatin1String("./")))
        candidate.remove(0, 2);
    while (candidate.endsWith(QLatin1Char('/')))
        candidate.chop(1);

    const bool anchored = p.startsWith(QLatin1Char('/'));
    if (anchored)
        p.remove(0, 1);
    // A trailing slash restricts the pattern to directories; the preview only
    // has to tell directories and files apart, so it is matched against the
    // cleaned path either way.
    while (p.endsWith(QLatin1Char('/')))
        p.chop(1);
    if (p.isEmpty())
        return false;
    // A slash inside the pattern anchors it at the repository root, like
    // gitignore does (with or without the leading slash).
    const bool innerSlash = p.contains(QLatin1Char('/'));

    // Translate the gitignore glob into a regular expression: "**" spans
    // directories, "*" stays inside one path component, "?" is one character.
    QString expr;
    for (int i = 0; i < p.size(); ++i) {
        const QChar c = p.at(i);
        if (c == QLatin1Char('*')) {
            if (i + 1 < p.size() && p.at(i + 1) == QLatin1Char('*')) {
                expr += QStringLiteral(".*");
                ++i;
            } else {
                expr += QStringLiteral("[^/]*");
            }
        } else if (c == QLatin1Char('?')) {
            expr += QStringLiteral("[^/]");
        } else if (QStringLiteral("\\^$.|()[]{}+").contains(c)) {
            expr += QLatin1Char('\\');
            expr += c;
        } else {
            expr += c;
        }
    }

    const QString head = (anchored || innerSlash) ? QString() : QStringLiteral("(^.*/)?");
    const QRegularExpression re(QStringLiteral("^") + head + expr + QStringLiteral("$"),
                                QRegularExpression::DotMatchesEverythingOption);
    return re.match(candidate).hasMatch();
}

// ---- export (git archive) ------------------------------------------------------------------

QString GitService::exportFileSuffix(ExportFormat format)
{
    switch (format) {
    case ExportFormat::Tar: return QStringLiteral(".tar");
    case ExportFormat::Zip: return QStringLiteral(".zip");
    case ExportFormat::Dir: return QString();
    }
    return QString();
}

GitService::Result GitService::exportRevision(const QString &rev, ExportFormat format, const QString &targetPath) const
{
    // Validate the revision first so the error message is about the revision,
    // not a half-written archive file.
    const Result verify = run({QStringLiteral("rev-parse"), QStringLiteral("--verify"),
                                QStringLiteral("%1^{commit}").arg(rev.trimmed().isEmpty()
                                    ? QStringLiteral("HEAD") : rev.trimmed())});
    if (!verify.ok()) {
        Result result = verify;
        result.stdErr = QStringLiteral("revision '%1' does not resolve to a commit: %2")
                            .arg(rev, verify.combinedError());
        return result;
    }
    const QString sha = verify.stdOut.trimmed();
    const QString target = targetPath.trimmed();
    if (target.isEmpty()) {
        Result result;
        result.started = true;
        result.exitCode = 1;
        result.stdErr = QStringLiteral("no export target given");
        return result;
    }

    if (format == ExportFormat::Tar || format == ExportFormat::Zip) {
        const QString parent = QFileInfo(target).absolutePath();
        if (!QDir(parent).mkpath(QStringLiteral("."))) {
            Result result;
            result.started = true;
            result.exitCode = 1;
            result.stdErr = QStringLiteral("could not create directory '%1'").arg(parent);
            return result;
        }
        return run({QStringLiteral("archive"), QStringLiteral("--format=%1").arg(format == ExportFormat::Zip
                            ? QStringLiteral("zip") : QStringLiteral("tar")),
                    QStringLiteral("--output=%1").arg(target), sha});
    }

    // Directory export: git archive writes a tar stream, `tar -x` unpacks it
    // into the target directory. The archive lands inside the target as a
    // temporary file and is removed afterwards.
    if (!QDir(target).mkpath(QStringLiteral("."))) {
        Result result;
        result.started = true;
        result.exitCode = 1;
        result.stdErr = QStringLiteral("could not create directory '%1'").arg(target);
        return result;
    }
    const QString tempArchive = target + QStringLiteral("/.tgit-export.tar");
    const Result archive = run({QStringLiteral("archive"), QStringLiteral("--format=tar"),
                                QStringLiteral("--output=%1").arg(tempArchive), sha});
    if (!archive.ok()) {
        QFile::remove(tempArchive);
        return archive;
    }
    const Result extract = runProcess(QStringLiteral("tar"), m_workDir,
                                      {QStringLiteral("-x"), QStringLiteral("-f"), tempArchive,
                                       QStringLiteral("-C"), target}, DefaultTimeoutMs);
    QFile::remove(tempArchive);
    return extract;
}
