#pragma once

// BlameRunner — the widget-free git access layer for tortoiseblame.
//
// Runs the git CLI (QProcess, no event loop needed) to turn "<file> at <rev>"
// into a filled BlameModel plus the extras the viewer needs (repository root,
// relative path, revision count for the info bar).
//
// Contract semantics implemented here (TASK-WAVEB section B1):
//   * rev defaults to HEAD (git blame <rev> -- <file>, never the worktree);
//   * if the file is unmerged/conflicted at HEAD and NO explicit --rev was
//     given, blaming fails with UnmergedAtHead so the caller can exit 1 with
//     a clear message. With an explicit rev, git blame reads the blob from
//     that revision and works fine on conflicted files.
//
// Hermetic tests drive this class directly against temporary fixture repos.

#include <QString>
#include <QStringList>

#include "blamemodel.h"

namespace blame {

struct BlameResult
{
    BlameModel model;
    QString repoRoot;        ///< toplevel of the enclosing repository
    QString relativePath;   ///< file path relative to repoRoot
    QString rev;            ///< effective revision ("HEAD" when not given)
    int revisionCount = 0;  ///< git rev-list --count <rev> -- <file> (info bar)

    int lineCount() const { return model.lineCount(); }
};

struct BlameError
{
    enum Code {
        None = 0,
        NotARepository,  ///< file is not inside a git repository
        UnmergedAtHead,  ///< conflicted file without an explicit rev
        BlameFailed,     ///< git blame failed (bad rev, path not in rev, ...)
        GitCrashed       ///< git did not run/finish
    };
    Code code = None;
    QString message;
};

class BlameRunner
{
public:
    /// The git binary used by the runner (overridable for tests via env
    /// TORTOISEBLAME_GIT, defaults to plain "git" from PATH).
    static QString gitExecutable();

    /// Blames `file` at `revSpec` (empty = HEAD). Returns false with `error`
    /// filled on failure; on success `result` holds the parsed model.
    /// `file` may be absolute or relative to the current directory. The file
    /// does NOT need to exist in the working tree (deleted files can be
    /// blamed at their revision, like upstream TortoiseGitBlame).
    static bool blameFile(const QString &file, const QString &revSpec,
                          BlameResult *result, BlameError *error);

    /// True if the path has unmerged index entries (ls-files -u).
    static bool isUnmerged(const QString &repoRoot, const QString &relativePath);

    /// Runs git -C workDir with args; returns true on exit code 0. Output is
    /// raw bytes (porcelain may carry binary content).
    static bool runGit(const QStringList &args, const QString &workDir,
                       int timeoutMs, QByteArray *stdOut = nullptr,
                       QByteArray *stdErr = nullptr, int *exitCode = nullptr);

    /// Timeout for the blame call itself (big files can take a while).
    enum { BlameTimeoutMs = 300000 };
    /// Timeouts for the small metadata calls.
    enum { GitTimeoutMs = 30000 };
};

} // namespace blame
