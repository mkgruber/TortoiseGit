#pragma once

#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

// GitService is the non-GUI git access layer of the tortoisegit application.
// All repository access goes through the `git` command line via QProcess,
// mirroring how the upstream TortoiseProc.exe calls git.exe (PORTING.md, section 6):
// credentials, ssh, hooks and aliases keep working unchanged.
//
// The class is deliberately free of any widget code so that it can be unit
// tested without a display. Synchronous calls block the caller (fine for
// status/log/commit); the Sync dialog uses the streaming runAsync() API.
class GitService : public QObject
{
    Q_OBJECT

public:
    static constexpr int DefaultTimeoutMs = 60000;

    struct Result
    {
        bool started = false;   // git process was launched
        bool timedOut = false;
        int exitCode = -1;      // -1 if crashed or not started
        QString stdOut;
        QString stdErr;

        bool ok() const { return started && !timedOut && exitCode == 0; }
        QString combinedError() const;
    };

    struct StatusEntry
    {
        QChar x;               // index (staged) status code
        QChar y;               // work tree status code
        QString path;          // path relative to the repository root
        QString oldPath;       // only for renames/copies

        bool untracked() const { return x == QLatin1Char('?') && y == QLatin1Char('?'); }
        bool conflicted() const;
        bool staged() const { return x != QLatin1Char(' ') && x != QLatin1Char('?'); }
        bool hasWorktreeChanges() const { return y != QLatin1Char(' ') && y != QLatin1Char('?'); }
        QString statusText() const;
        QString xyString() const { return QString(x) + QString(y); }
    };

    struct LogEntry
    {
        QString sha;
        QString author;
        QString date;       // git --date=iso
        QString refs;      // decorations, e.g. "HEAD -> main, tag: v1.0"
        QString subject;
        QString body;
    };

    struct FileChange
    {
        QString status;    // name-status letter, e.g. "A", "M", "R100"
        QString path;
        QString oldPath;   // only for renames/copies

        QString statusText() const;
    };

    struct ConfigEntry
    {
        QString key;
        QString value;
    };

    explicit GitService(const QString &workDir = QString(), QObject *parent = nullptr);

    QString workDir() const { return m_workDir; }
    void setWorkDir(const QString &dir) { m_workDir = dir; }

    // ---- synchronous process helpers
    Result run(const QStringList &args, int timeoutMs = DefaultTimeoutMs) const;
    static Result runIn(const QString &dir, const QStringList &args, int timeoutMs = DefaultTimeoutMs);

    // ---- repository
    bool isWorktree(QString *toplevel = nullptr) const;
    QString toplevel() const;          // empty when not inside a work tree
    QString currentBranch() const;     // "main", "HEAD" when detached, empty on error
    QString headSha() const;            // empty when HEAD does not resolve
    QString lastCommitMessage() const; // message of HEAD (used to prefill the commit dialog)

    // ---- status / log
    QList<StatusEntry> status(bool *ok = nullptr, QString *error = nullptr) const;
    QList<LogEntry> log(int maxCount, int skip = 0, bool *ok = nullptr, QString *error = nullptr) const;
    QList<FileChange> changedFiles(const QString &sha, bool *ok = nullptr, QString *error = nullptr) const;

    // ---- index and commits
    Result stage(const QString &path) const;
    Result unstage(const QString &path) const;
    Result commit(const QString &message, bool amend = false, QString *newSha = nullptr) const;

    // ---- remotes and streaming operations (fetch / pull / push)
    QStringList remotes(bool *ok = nullptr, QString *error = nullptr) const;
    void runAsync(const QStringList &args);
    bool isAsyncRunning() const { return m_async.state() != QProcess::NotRunning; }

    // ---- configuration
    QString configGet(const QString &key, bool *found = nullptr) const;
    Result configSet(const QString &key, const QString &value) const;
    Result configUnset(const QString &key) const;
    QList<ConfigEntry> configList(bool *ok = nullptr, QString *error = nullptr) const;

    // ---- revision actions (Log dialog context menu)
    Result createBranch(const QString &name, const QString &sha) const;
    Result switchToRevision(const QString &sha) const;

signals:
    void asyncOutput(const QString &chunk);          // combined stdout+stderr while running
    void asyncFinished(const GitService::Result &result);

private:
    static void report(bool *ok, QString *error, bool value, const QString &message);

    QString m_workDir;
    QProcess m_async;
};
