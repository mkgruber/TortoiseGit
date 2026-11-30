#pragma once

// MergeFixture — hermetic helpers for the port/merge tests.
//
// Every test builds its own throwaway files in a QTemporaryDir; the user's
// git configuration is never consulted (GIT_CONFIG_GLOBAL/GIT_CONFIG_SYSTEM
// are pointed at /dev/null for child processes), nothing touches the
// network. The smoke test runs the real tortoisemerge binary as a child
// process through runBin().

#include <QByteArray>
#include <QString>
#include <QStringList>

class QTemporaryDir;

class MergeFixture
{
public:
    MergeFixture();
    ~MergeFixture();

    bool isValid() const;
    QString dirPath() const;
    /// Absolute path of a file inside the temporary dir.
    QString filePath(const QString &name) const;

    /// Writes bytes; returns the absolute path. Fails hard (qFatal) when
    /// the file cannot be created — fixtures are part of the test setup.
    QString writeFile(const QString &name, const QByteArray &bytes);
    /// Writes the lines joined with LF (or CRLF), plus a final newline.
    QString writeLines(const QString &name, const QStringList &lines,
                      bool crlf = false);
    QByteArray readFileBytes(const QString &name);
    bool fileExists(const QString &name);

    /// Whether a `git` binary is available (real-git tests skip otherwise).
    static bool gitAvailable();

    struct ProcResult
    {
        bool started = false;
        int exitCode = -1;
        QString stdOut;
        QString stdErr;
    };
    /// Runs the real tortoisemerge binary (TORTOISEMERGE_BIN_PATH) with the
    /// given environment overrides; kills it after timeoutMs (exitCode -1).
    static ProcResult runBin(const QStringList &arguments,
                             const QString &workDir = QString(),
                             const QStringList &extraEnv = QStringList(),
                             int timeoutMs = 60000);

private:
    QTemporaryDir *m_dir = nullptr;
};
