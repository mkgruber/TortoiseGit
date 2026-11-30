#include "cli.h"
#include "version.h"

namespace
{

// Phase 1 (PORTING.md section 5) + phase 2 commands (ROADMAP-PHASE2.md 5.1)
// + the v2.1 addition (revisiongraph).
const QStringList kCommands = {
    QStringLiteral("about"), QStringLiteral("commit"), QStringLiteral("log"),
    QStringLiteral("sync"), QStringLiteral("settings"),
    QStringLiteral("clone"), QStringLiteral("switch"), QStringLiteral("merge"),
    QStringLiteral("rebase"), QStringLiteral("revert"), QStringLiteral("cleanup"),
    QStringLiteral("resolve"), QStringLiteral("tag"), QStringLiteral("stash"),
    QStringLiteral("rename"), QStringLiteral("ignore"), QStringLiteral("export"),
    QStringLiteral("revisiongraph"),
};

// Every command except about (no repository needed) and clone (the path is
// the not-yet-existing clone target, an optional prefill) needs a work tree.
const QStringList kPathCommands = {
    QStringLiteral("commit"), QStringLiteral("log"), QStringLiteral("sync"), QStringLiteral("settings"),
    QStringLiteral("switch"), QStringLiteral("merge"), QStringLiteral("rebase"),
    QStringLiteral("revert"), QStringLiteral("cleanup"), QStringLiteral("resolve"),
    QStringLiteral("tag"), QStringLiteral("stash"), QStringLiteral("rename"),
    QStringLiteral("ignore"), QStringLiteral("export"), QStringLiteral("revisiongraph"),
};

QString unquote(const QString &value)
{
    if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
        return value.mid(1, value.size() - 2);
    return value;
}

} // namespace

namespace Cli
{

ParsedCommandLine parse(const QStringList &arguments)
{
    ParsedCommandLine result;
    QString command;
    QString path;

    for (int i = 0; i < arguments.size(); ++i) {
        const QString token = arguments.at(i);

        if (token == QLatin1String("--help") || token == QLatin1String("-h")) {
            result.status = ParseStatus::ShowHelp;
            return result;
        }
        if (token == QLatin1String("--version")) {
            result.status = ParseStatus::ShowVersion;
            return result;
        }
        if (token == QLatin1String("--headless")) {
            result.headless = true;
            continue;
        }

        if (token.startsWith(QLatin1String("--"))) {
            // POSIX-style option: "--key value" or "--key=value"
            QString key = token.mid(2);
            QString value;
            bool haveValue = false;
            const int eq = key.indexOf(QLatin1Char('='));
            if (eq >= 0) {
                value = key.mid(eq + 1);
                key = key.left(eq);
                haveValue = true;
            }
            key = key.toLower();
            if (!haveValue) {
                if (i + 1 >= arguments.size()) {
                    result.errors << QStringLiteral("missing value for '--%1'").arg(key);
                    continue;
                }
                // A following token that looks like another option is not
                // eaten as a value; report a missing value instead.
                if (arguments.at(i + 1).startsWith(QLatin1String("--"))) {
                    result.errors << QStringLiteral("missing value for '--%1'").arg(key);
                    continue;
                }
                value = arguments.at(++i);
            }
            if (key == QLatin1String("command"))
                command = value;
            else if (key == QLatin1String("path"))
                path = unquote(value);
            else if (key == QLatin1String("url"))
                result.url = unquote(value);
            else if (key == QLatin1String("from"))
                result.from = unquote(value);
            else if (key == QLatin1String("to"))
                result.to = unquote(value);
            else if (key == QLatin1String("pattern"))
                result.pattern = unquote(value);
            else
                result.errors << QStringLiteral("unknown option '--%1'").arg(key);
            continue;
        }

        if (token.startsWith(QLatin1Char('/')) && token.size() > 1) {
            // TortoiseProc-style option: "/key:value" (value may be quoted)
            const int colon = token.indexOf(QLatin1Char(':'));
            if (colon < 0) {
                const QString key = token.mid(1).toLower();
                if (key == QLatin1String("help")) {
                    result.status = ParseStatus::ShowHelp;
                    return result;
                }
                if (key == QLatin1String("version")) {
                    result.status = ParseStatus::ShowVersion;
                    return result;
                }
                if (key == QLatin1String("headless")) {
                    result.headless = true;
                    continue;
                }
                result.errors << QStringLiteral("option '/%1' requires a value: '/%1:<value>'").arg(key);
                continue;
            }
            const QString key = token.mid(1, colon - 1).toLower();
            const QString value = unquote(token.mid(colon + 1));
            if (key == QLatin1String("command"))
                command = value;
            else if (key == QLatin1String("path"))
                path = value;
            else if (key == QLatin1String("url"))
                result.url = value;
            else if (key == QLatin1String("from"))
                result.from = value;
            else if (key == QLatin1String("to"))
                result.to = value;
            else if (key == QLatin1String("pattern"))
                result.pattern = value;
            else
                result.errors << QStringLiteral("unknown option '/%1'").arg(key);
            continue;
        }

        result.errors << QStringLiteral("unexpected argument '%1'").arg(token);
    }

    command = command.trimmed().toLower();
    if (!command.isEmpty() && !kCommands.contains(command))
        result.errors << QStringLiteral("unknown command '%1' (known commands: %2)")
                            .arg(command, kCommands.join(QLatin1String(", ")));
    if (kPathCommands.contains(command) && path.isEmpty())
        result.errors << QStringLiteral("command '%1' requires a path (--path <dir> or /path:<dir>)").arg(command);

    result.command = command;
    result.path = path;
    return result;
}

QString versionText()
{
    return QStringLiteral("tortoisegit " TORTOISEGIT_VERSION);
}

QString usageText()
{
    return QStringLiteral(
        "tortoisegit " TORTOISEGIT_VERSION " - cross-platform TortoiseGit GUI (TortoiseProc replacement)\n"
        "\n"
        "Usage:\n"
        "  tortoisegit                                  show the About dialog\n"
        "  tortoisegit /command:<cmd> /path:<dir>        TortoiseProc-style invocation\n"
        "  tortoisegit --command <cmd> --path <dir>      POSIX-style invocation\n"
        "\n"
        "Commands (phase 1):\n"
        "  about       show the About dialog (default when no arguments are given)\n"
        "  commit      show the Commit dialog for the repository at <dir>\n"
        "  log         show the Log dialog (revision history)\n"
        "  sync        show the Sync dialog (fetch / pull / push)\n"
        "  settings    show the Settings dialog (git config)\n"
        "Commands (phase 2):\n"
        "  clone       show the Clone dialog (--url, --path prefill the target)\n"
        "  switch      show the Switch dialog (checkout / switch branches)\n"
        "  merge       show the Merge dialog (merge, conflicts listed afterwards)\n"
        "  rebase      show the Rebase dialog (rebase onto a ref, abort action)\n"
        "  revert      show the Revert dialog (restore selected paths)\n"
        "  cleanup     show the Cleanup dialog (preview + git clean)\n"
        "  resolve     show the Resolve dialog (conflicts, stage, git mergetool)\n"
        "  tag         show the Tag manager (list / create / delete tags)\n"
        "  stash       show the Stash manager (save / apply / pop / drop)\n"
        "  rename      show the Rename dialog (--from / --to prefill)\n"
        "  ignore      show the Ignore dialog (--pattern prefill)\n"
        "  export      show the Export dialog (tar / zip / directory)\n"
        "Commands (v2.1):\n"
        "  revisiongraph  show the Revision Graph window (lane graph of all refs)\n"
        "\n"
        "Options:\n"
        "  /command:<cmd> | --command <cmd> | --command=<cmd>\n"
        "  /path:<dir>    | --path <dir>    | --path=<dir>\n"
        "  /url:<url>     | --url <url>     | --url=<url>      (clone prefill)\n"
        "  /from:<path>   | --from <path>   | --from=<path>    (rename prefill)\n"
        "  /to:<path>     | --to <path>     | --to=<path>      (rename prefill)\n"
        "  /pattern:<pat> | --pattern <pat> | --pattern=<pat>  (ignore prefill)\n"
        "  --headless   run without GUI: 'about' prints the version; phase-1\n"
        "               dialog commands exit 2, phase-2 and v2.1 dialog commands\n"
        "               exit 1 (no headless variant is implemented for them yet)\n"
        "  --help, -h   print this help text and exit\n"
        "  --version    print the version and exit\n"
        "\n"
        "Exit codes: 0 = success, 1 = git/runtime error, 2 = usage error.\n");
}

} // namespace Cli
