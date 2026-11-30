#pragma once

// GitFixture — hermetic temporary git repository for the blame tests.
//
// Every test builds its own throwaway repository in a QTemporaryDir: no
// shared fixtures, no network, no dependency on any user-level git config
// (GIT_CONFIG_GLOBAL/GIT_CONFIG_SYSTEM are pointed at /dev/null and the
// commit identity comes from explicit env vars). Tests therefore run
// identically on any machine with a `git` binary — including the CI runner.

#include <QByteArray>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

class QTemporaryDir;

class GitFixture
{
public:
    GitFixture();
    ~GitFixture();

    bool isValid() const { return m_valid; }
    /// Repository root (the temporary dir).
    QString path() const;
    /// Absolute path of a file inside the repository.
    QString filePath(const QString &relative) const;

    void writeFile(const QString &relative, const QByteArray &content);
    bool removeFile(const QString &relative);

    /// Runs `git -C <repo> <args>`; returns true on exit code 0.
    bool git(const QStringList &args, QByteArray *stdOut = nullptr,
             QByteArray *stdErr = nullptr) const;

    bool add(const QString &relative);
    /// Commits the staged/index paths (default: everything) with the given
    /// author identity and ISO date ("2024-03-01T10:00:00 +0200").
    bool commitAs(const QString &author, const QString &email,
                  const QString &isoDate, const QString &message);

    /// Leaves the repository with an unmerged (conflicted) `relative` file.
    /// Base content, then "ours" and "theirs" edits on two branches.
    void makeConflict(const QString &relative, const QByteArray &base,
                      const QByteArray &ours, const QByteArray &theirs);

private:
    QProcessEnvironment blameEnv() const;

    QTemporaryDir *m_dir = nullptr;
    bool m_valid = false;
};
