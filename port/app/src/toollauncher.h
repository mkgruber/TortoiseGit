#pragma once

#include <QString>
#include <QStringList>

class GitService;

// ToolLauncher wires the merged Wave-A satellite tools (tortoiseudiff,
// tortoiseidiff) and tortoiseblame into the application. It owns the exact
// launcher argv of the tool contracts and the mechanics: PATH resolution,
// QProcess::startDetached (the UI never waits for a tool to exit) and the
// error text for a missing tool.
//
// Contracts (binding, ROADMAP-PHASE2.md section 5.3 / the section B1 blame
// contract): tortoiseblame <file> [--rev <rev>], tortoiseudiff [file|-],
// tortoiseidiff <left> <right>.
//
// The class is free of widget code: launch failures return false / an error
// message; the dialogs show the message box.
class ToolLauncher
{
public:
    // A fully prepared detached launch.
    struct Launch
    {
        QString program;          // resolved executable path (empty: not found on PATH)
        QStringList arguments;   // exact argv per the tool contract
        QString workingDirectory;
    };

    // ---- argv construction (the binding contracts)
    // tortoiseblame <file> --rev <rev>  (section B1: blame <file> at revision <rev>)
    static Launch blame(const QString &workDir, const QString &file, const QString &rev);
    // tortoiseudiff <diffFile>  (section 5.3: tortoiseudiff [file|-])
    static Launch udiff(const QString &workDir, const QString &diffFile);
    // tortoiseidiff <head> <worktree>  (section 5.3: tortoiseidiff <left> <right>)
    static Launch idiff(const QString &workDir, const QString &headFile, const QString &worktreeFile);

    // ---- resolution + execution
    // Absolute path of the tool on PATH, or an empty string when missing.
    static QString toolPath(const QString &toolName);
    // Resolves the program, starts it detached and never waits for it.
    // Returns false when the tool is missing or could not be started.
    static bool startDetached(const Launch &launch);
    // Error message shown when a launch failed (also used by the tests).
    static QString missingToolMessage(const QString &toolName);

    // ---- diff transport (tortoiseudiff)
    // Writes diffText into a temporary .diff file and returns its absolute
    // path, or an empty string on error. Files land in one per-run directory
    // under the system temp (see tempDir()); directories of runs that ended
    // more than a day ago are swept on first use.
    static QString writeDiffTempFile(const QString &diffText, QString *error = nullptr);
    // The per-run directory for launcher temp files (creates it on demand).
    static QString tempDir();

    // ---- helpers
    // Image extensions the Commit dialog offers "Compare images" for.
    static bool isImageFile(const QString &path);
    // Writes the file as of <rev> (binary-safe, keeps the extension so the
    // image tool can identify the format) into a temp file, for
    // tortoiseidiff <head> <worktree>. Empty string on error.
    static QString writeRevisionTempFile(GitService *git, const QString &rev,
                                         const QString &path, QString *error = nullptr);
};
