#pragma once

#include <QList>
#include <QString>

// HooksCatalog enumerates the hook scripts of a repository's hooks
// directory for the Settings "Hooks" tab — the port's counterpart of
// upstream's client-side hook scripts settings page (src/TortoiseProc/
// Settings/SetHooks.cpp; on Linux the hooks are git's own .git/hooks
// scripts, there is no TortoiseGit-specific hook engine).
//
// Built-in sample detection (git's `git init` templates): a file whose
// name ends in ".sample" is a shipped template and never runs; any other
// file runs only when it carries the executable bit, exactly like git
// itself decides. Widget-free and unit-testable without a display.
struct HookInfo
{
    QString name;             // file name inside the hooks directory
    QString path;            // absolute path
    bool isSample = false;   // name ends in ".sample" (git's template)
    bool executable = false; // executable bit set (git only runs those)

    bool active() const { return !isSample && executable; }
};

class HooksCatalog
{
public:
    // All hook files in hooksDir, sorted by name (dirs are skipped).
    static QList<HookInfo> enumerate(const QString &hooksDir);

    // True when the directory exists (a missing hooks dir is shown as such
    // in the Settings tab).
    static bool dirExists(const QString &hooksDir);

    // The hook file's content (hooks are scripts, i.e. text); empty with
    // *error set when the file cannot be read.
    static QString readContent(const QString &path, QString *error = nullptr);

    // Opens the file in the system editor: QDesktopServices::openUrl
    // dispatches to xdg-open on Linux. Returns false (with *error set)
    // when the file does not exist or the handler could not be started.
    static bool openInSystemEditor(const QString &path, QString *error = nullptr);
};
