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
    QString path;         // path inside a git work tree; may be empty
    bool headless = false;
    QStringList errors;   // non-empty => usage error, exit code 2
};

// Parses tortoisegit arguments (without argv[0]). Accepts both the
// TortoiseProc-style "/command:commit /path:<dir>" and the POSIX-style
// "--command commit --path <dir>" syntaxes (PORTING.md, section 5).
ParsedCommandLine parse(const QStringList &arguments);

QString usageText();
QString versionText();

} // namespace Cli
