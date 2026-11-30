#pragma once

#include <QString>
#include <QStringList>

namespace Cli
{

enum class ParseStatus
{
    Ok,
    ShowHelp,
    ShowVersion,
};

struct ParsedCommandLine
{
    ParseStatus status = ParseStatus::Ok;
    QString command;      // lower-case command name; empty means "about"
    QString path;         // path inside a git work tree (or the clone target for "clone"); may be empty
    bool headless = false;
    // Prefill hints for the phase-2 commands (ROADMAP-PHASE2.md section 5.1):
    // they pre-populate the matching dialog; they never run git on their own.
    QString url;          // clone: repository URL
    QString from;         // rename: source path prefill
    QString to;           // rename: target path prefill
    QString pattern;      // ignore: pattern prefill
    QStringList errors;   // non-empty => usage error, exit code 2
};

// Parses tortoisegit arguments (without argv[0]). Accepts both the
// TortoiseProc-style "/command:commit /path:<dir>" and the POSIX-style
// "--command commit --path <dir>" syntaxes (PORTING.md, section 5), plus the
// phase-2 commands and their prefill options (ROADMAP-PHASE2.md, section 5.1).
ParsedCommandLine parse(const QStringList &arguments);

QString usageText();
QString versionText();

} // namespace Cli
