#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QTextStream>

#include "cli.h"
#include "apptranslations.h"
#include "gitservice.h"
#include "version.h"
#include "dialogs/AboutDialog.h"
#include "dialogs/CleanupDialog.h"
#include "dialogs/CloneDialog.h"
#include "dialogs/CommitDialog.h"
#include "dialogs/ConflictListDialog.h"
#include "dialogs/ExportDialog.h"
#include "dialogs/IgnoreDialog.h"
#include "dialogs/LogDialog.h"
#include "dialogs/MergeDialog.h"
#include "dialogs/RebaseDialog.h"
#include "dialogs/RenameDialog.h"
#include "dialogs/ResolveDialog.h"
#include "dialogs/RevertDialog.h"
#include "dialogs/RevisionGraphDialog.h"
#include "dialogs/SettingsDialog.h"
#include "dialogs/StashManagerDialog.h"
#include "dialogs/SwitchDialog.h"
#include "dialogs/SyncDialog.h"
#include "dialogs/TagManagerDialog.h"

namespace
{

void printError(const QString &message)
{
    QTextStream(stderr) << "tortoisegit: " << message << Qt::endl;
}

const QStringList kPhase1DialogCommands = {QStringLiteral("commit"), QStringLiteral("log"),
                                           QStringLiteral("sync"), QStringLiteral("settings")};

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("tortoisegit"));
    QCoreApplication::setOrganizationName(QStringLiteral("TortoiseGit"));
    QCoreApplication::setApplicationVersion(QLatin1String(TORTOISEGIT_VERSION));

    const Cli::ParsedCommandLine parsed = Cli::parse(app.arguments().mid(1));

    QTextStream out(stdout);
    if (parsed.status == Cli::ParseStatus::ShowHelp) {
        out << Cli::usageText();
        return 0;
    }
    if (parsed.status == Cli::ParseStatus::ShowVersion) {
        out << Cli::versionText() << Qt::endl;
        return 0;
    }
    if (!parsed.errors.isEmpty()) {
        for (const QString &error : parsed.errors)
            printError(error);
        QTextStream(stderr) << Cli::usageText();
        return 2;
    }

    const QString command = parsed.command.isEmpty() ? QStringLiteral("about") : parsed.command;

    // Language (Wave C): install the Qt translators before the first widget
    // is created. The language comes from git config (tortoisegit.language,
    // merged repo+global — an unset value means "System default") and the
    // catalogs load from the section-B2 locations; an empty result keeps
    // the untranslated English source texts.
    {
        GitService languageGit(parsed.path);
        const QString language = AppTranslations::effectiveLanguage(languageGit);
        if (!language.isEmpty())
            AppTranslations::installTranslator(language);
    }

    // Headless mode: no widgets at all (ROADMAP-PHASE2.md section 5.1).
    // 'about' prints the version; the phase-1 dialog commands keep their
    // phase-1 semantics (exit 2 inside a work tree); the phase-2/v2.1
    // commands have no headless variant and fail with exit 1.
    if (parsed.headless) {
        if (command == QLatin1String("about")) {
            out << Cli::versionText() << Qt::endl;
            return 0;
        }
        if (command == QLatin1String("clone")) {
            printError(QStringLiteral("command '%1' needs a display; no --headless variant "
                                       "is implemented for it.").arg(command));
            return 1;
        }
        GitService git(parsed.path);
        if (!git.isWorktree()) {
            printError(QStringLiteral("'%1' is not inside a git working tree.").arg(parsed.path));
            return 1;
        }
        if (kPhase1DialogCommands.contains(command)) {
            printError(QStringLiteral("command '%1' needs a display; with --headless only "
                                     "'about' is supported.").arg(command));
            return 2;
        }
        printError(QStringLiteral("command '%1' needs a display; no --headless variant is "
                                  "implemented for it.").arg(command));
        return 1;
    }

    if (command == QLatin1String("about")) {
        AboutDialog dialog;
        dialog.exec();
        return 0;
    }

    // clone does not need an existing work tree: the path is the clone
    // target (a prefill hint, section 5.1).
    if (command == QLatin1String("clone")) {
        GitService git;
        CloneDialog dialog(&git, parsed.url, parsed.path);
        dialog.exec();
        return 0;
    }

    // Resolve the work tree: accept a file (use its folder) or a folder.
    QString workPath = parsed.path;
    const QFileInfo info(workPath);
    if (info.isFile())
        workPath = info.absolutePath();

    GitService git(workPath);
    QString toplevel;
    if (!git.isWorktree(&toplevel)) {
        const QString message = QStringLiteral("'%1' is not inside a git working tree.\n"
                                               "Please open a repository folder "
                                               "(or a file inside one).")
                                    .arg(parsed.path);
        QMessageBox::warning(nullptr, QStringLiteral("TortoiseGit"), message);
        return 1;
    }
    git.setWorkDir(toplevel);

    if (command == QLatin1String("commit")) {
        CommitDialog dialog(&git);
        dialog.exec();
    } else if (command == QLatin1String("log")) {
        LogDialog dialog(&git);
        dialog.exec();
    } else if (command == QLatin1String("sync")) {
        SyncDialog dialog(&git);
        dialog.exec();
    } else if (command == QLatin1String("settings")) {
        SettingsDialog dialog(&git);
        dialog.exec();
    } else if (command == QLatin1String("switch")) {
        SwitchDialog dialog(&git);
        dialog.exec();
    } else if (command == QLatin1String("merge")) {
        MergeDialog dialog(&git);
        dialog.exec();
    } else if (command == QLatin1String("rebase")) {
        RebaseDialog dialog(&git);
        dialog.exec();
    } else if (command == QLatin1String("revert")) {
        RevertDialog dialog(&git);
        dialog.exec();
    } else if (command == QLatin1String("cleanup")) {
        CleanupDialog dialog(&git);
        dialog.exec();
    } else if (command == QLatin1String("resolve")) {
        ResolveDialog dialog(&git);
        dialog.exec();
    } else if (command == QLatin1String("tag")) {
        TagManagerDialog dialog(&git);
        dialog.exec();
    } else if (command == QLatin1String("stash")) {
        StashManagerDialog dialog(&git);
        dialog.exec();
    } else if (command == QLatin1String("rename")) {
        RenameDialog dialog(&git, parsed.from, parsed.to);
        dialog.exec();
    } else if (command == QLatin1String("ignore")) {
        IgnoreDialog dialog(&git, parsed.pattern);
        dialog.exec();
    } else if (command == QLatin1String("export")) {
        ExportDialog dialog(&git);
        dialog.exec();
    } else if (command == QLatin1String("revisiongraph")) {
        // v2.1 addition: the revision graph window over all refs.
        RevisionGraphDialog dialog(&git);
        dialog.exec();
    }
    return 0;
}
