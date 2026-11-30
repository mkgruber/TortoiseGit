#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QTextStream>

#include "cli.h"
#include "gitservice.h"
#include "version.h"
#include "dialogs/AboutDialog.h"
#include "dialogs/CommitDialog.h"
#include "dialogs/LogDialog.h"
#include "dialogs/SettingsDialog.h"
#include "dialogs/SyncDialog.h"

namespace
{

void printError(const QString &message)
{
    QTextStream(stderr) << "tortoisegit: " << message << Qt::endl;
}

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

    // Headless mode: no widgets at all. Only `about` (version output) makes
    // sense without a display; other commands exit 2. Errors go to stderr.
    if (parsed.headless) {
        if (command == QLatin1String("about")) {
            out << Cli::versionText() << Qt::endl;
            return 0;
        }
        GitService git(parsed.path);
        if (!git.isWorktree()) {
            printError(QStringLiteral("'%1' is not inside a git working tree.").arg(parsed.path));
            return 1;
        }
        printError(QStringLiteral("command '%1' needs a display; with --headless only 'about' is supported.")
                       .arg(command));
        return 2;
    }

    if (command == QLatin1String("about")) {
        AboutDialog dialog;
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
    }
    return 0;
}
