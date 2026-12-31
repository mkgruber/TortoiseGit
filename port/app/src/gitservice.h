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

    // One entry of the revision graph: the log data plus the parent list
    // (first parent first) the lane layout is computed from.
    struct GraphCommit
    {
        QString sha;
        QStringList parents;
        QString author;
        QString date;       // git --date=iso
        QString refs;       // decorations, e.g. "HEAD -> main, tag: v1.0"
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

    // A ref for the pickers: local branch, remote branch or tag.
    struct RefInfo
    {
        QString name;      // short name: "main", "origin/main", "v1.0"
        QString type;      // "branch", "remote" or "tag"
        bool current = false;   // HEAD points here (local branches only)
        QString upstream;  // tracking branch, local branches only
        QString subject;   // subject line of the tip commit
    };

    struct TagInfo
    {
        QString name;
        QString sha;        // object the ref points to (tag object or commit)
        QString target;     // dereferenced commit sha
        bool annotated = false;
        QString subject;    // tag message subject for annotated tags
    };

    struct StashInfo
    {
        int index = 0;      // N in stash@{N}
        QString sha;
        QString branch;     // branch name parsed from "On <branch>: ..." / "WIP on <branch>: ..."
        QString subject;    // full subject line
    };

    // One entry of the cleanup preview (git clean dry run).
    struct CleanItem
    {
        enum Kind { UntrackedFile, UntrackedDir, IgnoredEntry };
        QString path;       // as printed by git clean -n (dirs keep their trailing '/')
        Kind kind = UntrackedFile;

        bool isDir() const { return kind == UntrackedDir || path.endsWith(QLatin1Char('/')); }
        QString groupText() const;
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
    // The hooks directory: core.hooksPath (absolute, or relative to the
    // work tree) when configured, otherwise <git-dir>/hooks (Wave C: the
    // Settings hooks tab). Empty when the git dir cannot be resolved.
    QString hooksDir() const;
    QString currentBranch() const;     // "main", "HEAD" when detached, empty on error
    QString headSha() const;            // empty when HEAD does not resolve
    QString lastCommitMessage() const; // message of HEAD (used to prefill the commit dialog)

    // ---- status / log
    QList<StatusEntry> status(bool *ok = nullptr, QString *error = nullptr) const;
    QList<LogEntry> log(int maxCount, int skip = 0, bool *ok = nullptr, QString *error = nullptr) const;
    QList<GraphCommit> graphCommits(int maxCount, bool *ok = nullptr, QString *error = nullptr) const;

    // ---- diffs for the tool launchers (Log/Commit context menus)
    // Unified diff of a whole revision (or one path inside it). A root
    // commit is diffed against the empty tree (git diff-tree --root).
    QString revisionDiff(const QString &sha, const QString &path = QString(),
                          bool *ok = nullptr, QString *error = nullptr) const;
    // Unified diff of a working-tree path: staged (--cached) or unstaged;
    // untracked files are diffed against /dev/null (exit code 1 == differs).
    QString pathDiff(const QString &path, bool staged, bool *ok = nullptr, QString *error = nullptr) const;
    // True when the path exists in the given revision (git cat-file -e).
    bool fileExistsInRevision(const QString &rev, const QString &path) const;
    // Writes the file as of <rev> (binary-safe) to targetPath; for the
    // image comparison (tortoiseidiff <head> <worktree>).
    bool extractRevisionFile(const QString &rev, const QString &path, const QString &targetPath,
                             QString *error = nullptr) const;
    bool extractConflictStage(int stage, const QString &path, const QString &targetPath,
                              QString *error = nullptr) const;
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

    // ---- refs (switch / merge / rebase pickers)
    // Local branches, remote branches and tags in one list. Remote HEAD
    // placeholders (e.g. "origin/HEAD") are skipped.
    QList<RefInfo> refs(bool *ok = nullptr, QString *error = nullptr) const;

    // ---- clone (the workDir is the parent directory the clone is created in)
    static QStringList cloneArgs(const QString &url, const QString &targetDir, bool recursive);
    Result clone(const QString &url, const QString &targetDir, bool recursive) const;

    // ---- switch / dirty-state guard
    bool isDirty(bool *ok = nullptr, QString *error = nullptr) const;   // tracked files have staged/work tree changes
    Result switchBranch(const QString &name) const;                     // local branch (git checkout <name>)
    Result createTrackingBranch(const QString &remoteRef) const;        // "origin/x" -> local "x" tracking it

    // ---- merge
    enum class MergeStrategy { Default, FastForwardOnly, NoFastForward, Squash };
    static QStringList mergeArgs(const QString &ref, MergeStrategy strategy);
    Result merge(const QString &ref, MergeStrategy strategy) const;
    QList<StatusEntry> unmergedFiles(bool *ok = nullptr, QString *error = nullptr) const; // conflicted paths
    bool mergeInProgress() const;    // MERGE_HEAD exists
    Result mergeAbort() const;

    // ---- rebase
    Result rebase(const QString &ontoRef) const;
    Result rebaseAbort() const;
    bool rebaseInProgress() const;   // rebase-merge or rebase-apply state present

    // ---- revert selected paths (restore from HEAD or a specified revision)
    Result revertPaths(const QStringList &paths, const QString &sourceRev = QString()) const;

    // ---- cleanup (git clean)
    QList<CleanItem> cleanPreview(bool *ok = nullptr, QString *error = nullptr) const; // dry run: files, dirs, ignored
    Result clean(const QStringList &paths, bool includeIgnored) const;

    // ---- conflict resolution
    static QStringList mergetoolArgs(const QString &path);   // git mergetool --no-prompt -- <path>
    Result mergetoolSync(const QString &path) const;         // synchronous (tests / non-interactive tools)
    void mergetoolAsync(const QString &path);                // streaming, used by the resolve dialog

    // ---- tags
    QList<TagInfo> tags(bool *ok = nullptr, QString *error = nullptr) const;
    Result createTag(const QString &name, const QString &rev = QString(),
                     const QString &message = QString()) const;   // empty message -> lightweight tag
    Result deleteTag(const QString &name) const;

    // ---- stash
    QList<StashInfo> stashList(bool *ok = nullptr, QString *error = nullptr) const;
    Result stashSave(const QString &message, bool keepIndex, bool includeUntracked) const;
    Result stashApply(int index) const;
    Result stashPop(int index) const;
    Result stashDrop(int index) const;

    // ---- rename (git mv)
    Result move(const QString &from, const QString &to) const;

    // ---- ignore
    enum class IgnoreTarget { Repo, LocalOnly };   // .gitignore vs .git/info/exclude
    Result ignore(const QString &pattern, IgnoreTarget target) const;
    // Approximate gitignore-style glob match used to preview the effect of an
    // ignore pattern (no slash -> match the file name at any depth, leading
    // slash -> anchor at the repository root, trailing slash -> directories).
    static bool patternMatchesPath(const QString &pattern, const QString &path);

    // ---- export (git archive)
    enum class ExportFormat { Tar, Zip, Dir };
    static QString exportFileSuffix(ExportFormat format);
    Result exportRevision(const QString &rev, ExportFormat format, const QString &targetPath) const;

signals:
    void asyncOutput(const QString &chunk);          // combined stdout+stderr while running
    void asyncFinished(const GitService::Result &result);

private:
    static void report(bool *ok, QString *error, bool value, const QString &message);
    bool extractObject(const QString &objectSpec, const QString &targetPath, QString *error) const;
    QString gitDir() const;   // absolute .git directory (empty on error)

    QString m_workDir;
    QProcess m_async;
};
