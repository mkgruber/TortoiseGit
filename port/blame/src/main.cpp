// tortoiseblame — cross-platform TortoiseGitBlame (git blame viewer).
//
// §B1 launcher contract (TASK-WAVEB.md, binding):
//   tortoiseblame <file> [--rev <rev>] [--line <n>]
//     file      the file to blame (path inside a git repository; may be
//               absolute or relative to the current directory)
//     --rev     blame this revision instead of HEAD (any rev accepted by
//               git: HEAD~1, branch, tag, sha, ...)
//     --line    scroll to and highlight line n (1-based)
//   Default revision is HEAD. If the file is unmerged/conflicted at HEAD and
//   no explicit --rev is given, the tool exits 1 with a clear message.
//   Exit codes: 0 success, 1 git/runtime error, 2 usage error.
//
// `--selftest [file]` is an internal, additive test hook (precedent: the
// port/udiff tools): it parses and renders the window offscreen, prints a
// deterministic model summary instead of running the event loop, and exits
// 0/1. Without a file argument it uses an embedded porcelain sample (no
// git repository needed); with a file argument it runs the complete git
// pipeline against that file (honoring --rev/--line).

#include <QApplication>
#include <QCoreApplication>
#include <QMessageBox>
#include <QTextStream>

#include <utility>

#include "blamemodel.h"
#include "blameview.h"
#include "gitblamerunner.h"
#include "mainwindow.h"
#include "sampleporcelain.h"

#ifndef TORTOISEBLAME_VERSION
#define TORTOISEBLAME_VERSION "0.1.0"
#endif

namespace {

void printUsage()
{
    QTextStream out(stdout);
    out << "Usage: tortoiseblame <file> [--rev <rev>] [--line <n>]\n"
        << "  Shows a git blame view of <file> at revision <rev> (default: HEAD).\n"
        << "  If <file> is unmerged/conflicted at HEAD and no --rev is given,\n"
        << "  the tool exits with an error (exit code 1).\n\n"
        << "Options:\n"
        << "  --rev <rev>        blame this revision (HEAD~1, branch, tag, sha, ...)\n"
        << "  --line <n>         scroll to and highlight line n (1-based)\n"
        << "  --help             show this help\n"
        << "  --version          show version information\n"
        << "  --selftest [file]  internal: parse + render offscreen, print model summary\n\n"
        << "Exit codes: 0 success, 1 git/runtime error, 2 usage error.\n";
}

struct Options
{
    QString file;
    QString rev;
    bool revGiven = false;
    int line = 0;
    bool lineGiven = false;
    bool selftest = false;
};

// Parses argv; returns 0 to continue, or the process exit code on a usage
// decision (help/version printed, usage error).
int parseArguments(const QStringList &args, Options *options, QString *error)
{
    bool endOfOptions = false;
    for (int k = 0; k < args.size(); ++k) {
        const QString arg = args.at(k);
        if (!endOfOptions && arg == QLatin1String("--")) {
            endOfOptions = true;
            continue;
        }
        if (!endOfOptions && (arg == QLatin1String("--help") || arg == QLatin1String("-h"))) {
            printUsage();
            return 0;
        }
        if (!endOfOptions && arg == QLatin1String("--version")) {
            QTextStream(stdout) << "tortoiseblame " << TORTOISEBLAME_VERSION << "\n";
            return 0;
        }
        if (!endOfOptions && arg == QLatin1String("--selftest")) {
            options->selftest = true;
            continue;
        }
        if (!endOfOptions && arg == QLatin1String("--rev")) {
            if (k + 1 >= args.size()) {
                *error = QStringLiteral("--rev requires a revision argument");
                return 2;
            }
            options->rev = args.at(++k);
            options->revGiven = true;
            continue;
        }
        if (!endOfOptions && arg == QLatin1String("--line")) {
            if (k + 1 >= args.size()) {
                *error = QStringLiteral("--line requires a line number argument");
                return 2;
            }
            const QString value = args.at(++k);
            bool ok = false;
            const int parsed = value.toInt(&ok);
            if (!ok || parsed < 1) {
                *error = QStringLiteral("invalid line number '%1' (must be a positive integer)")
                             .arg(value);
                return 2;
            }
            options->line = parsed;
            options->lineGiven = true;
            continue;
        }
        if (!endOfOptions && arg.startsWith(QLatin1Char('-'))) {
            *error = QStringLiteral("unknown option '%1'").arg(arg);
            return 2;
        }
        if (!options->file.isEmpty()) {
            *error = QStringLiteral("only one file can be given");
            return 2;
        }
        options->file = arg;
    }
    if (!options->selftest && options->file.isEmpty()) {
        *error = QStringLiteral("missing <file> argument");
        return 2;
    }
    return -1; // continue
}

QString escapedForDump(const QString &text)
{
    QString out = text;
    out.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
    out.replace(QLatin1Char('"'), QLatin1String("\\\""));
    out.replace(QLatin1Char('\n'), QLatin1String("\\n"));
    out.replace(QLatin1Char('\t'), QLatin1String("\\t"));
    if (out.size() > 100)
        out = out.left(100) + QStringLiteral("...");
    return out;
}

void dumpSummary(QTextStream *out, MainWindow *window, const QString &fileLabel,
                 const QString &revLabel, int revisionCount, int targetLine)
{
    const blame::BlameModel &model = window->model();
    *out << "blame-selftest: file=\"" << escapedForDump(fileLabel)
         << "\" rev=" << revLabel
         << " lines=" << model.lineCount()
         << " commits=" << model.commitCount()
         << " revisions=" << revisionCount
         << " issues=" << model.issues.size()
         << " dropped=" << model.droppedIssues
         << " target-line=" << targetLine << "\n";
    for (const blame::BlameLine &line : std::as_const(model.lines)) {
        *out << "blame-selftest: line[" << line.lineNumber - 1 << "]"
             << " num=" << line.lineNumber
             << " sha=" << line.sha.left(8)
             << " author=\"" << escapedForDump(line.author) << "\""
             << " date=\"" << blame::BlameModel::formatDate(line.authorTime, line.authorTz) << "\""
             << " boundary=" << (line.boundary ? 1 : 0)
             << " fake=" << (line.fakeAncestor ? 1 : 0)
             << " summary=\"" << escapedForDump(line.summary) << "\""
             << " text=\"" << escapedForDump(line.text) << "\"\n";
    }
    for (const QString &sha : model.shaOrder()) {
        const blame::CommitInfo *ci = model.commitForSha(sha);
        if (ci)
            *out << "blame-selftest: commit[" << sha.left(8) << "]"
                 << " sha=" << sha
                 << " author=\"" << escapedForDump(ci->author) << "\""
                 << " summary=\"" << escapedForDump(ci->summary) << "\""
                 << " boundary=" << (ci->boundary ? 1 : 0)
                 << " previous="
                 << (ci->hasPrevious ? ci->previousSha.left(8) + " "
                                       + escapedForDump(ci->previousFile)
                                    : QString())
                 << "\n";
    }
}

int runSelftest(const Options &options)
{
    QTextStream out(stdout);
    QTextStream err(stderr);

    MainWindow window;
    QString fileLabel;
    QString revLabel;
    int revisionCount = 0;

    if (options.file.isEmpty()) {
        // Embedded sample: full parse + render, no git needed.
        const QByteArray sample = QByteArray(blame::kSamplePorcelain);
        const blame::BlameModel model = blame::BlameModel::parse(sample);
        fileLabel = QStringLiteral("(embedded sample)");
        revLabel = QStringLiteral("(embedded)");
        window.loadBlameModel(model, fileLabel);
        if (options.lineGiven)
            window.setTargetLine(options.line);
    } else {
        blame::BlameResult result;
        blame::BlameError error;
        if (!blame::BlameRunner::blameFile(options.file, options.rev, &result,
                                            &error)) {
            err << "tortoiseblame: " << error.message << "\n";
            return 1;
        }
        fileLabel = result.relativePath;
        revLabel = result.rev;
        revisionCount = result.revisionCount;
        window.loadBlameResult(result);
        if (options.lineGiven)
            window.setTargetLine(options.line);
    }

    window.show();
    for (int k = 0; k < 3; ++k)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    // Exercise navigation offscreen.
    if (!window.model().isEmpty())
        window.blameView()->setCurrentLineNumber(window.model().lines.first().lineNumber);
    window.findNext(QStringLiteral("line"), false);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);

    dumpSummary(&out, &window, fileLabel, revLabel, revisionCount,
                window.targetLine());
    return 0;
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("tortoiseblame"));
    QApplication::setApplicationVersion(QLatin1String(TORTOISEBLAME_VERSION));
    QApplication::setOrganizationName(QStringLiteral("TortoiseGit"));

    QStringList args;
    for (int k = 1; k < argc; ++k)
        args.append(QString::fromLocal8Bit(argv[k]));

    Options options;
    QString usageError;
    const int decision = parseArguments(args, &options, &usageError);
    if (decision == 0)
        return 0; // help/version printed
    if (decision == 2) {
        QTextStream(stderr) << "tortoiseblame: " << usageError << "\n";
        printUsage();
        return 2;
    }

    if (options.selftest)
        return runSelftest(options);

    blame::BlameResult result;
    blame::BlameError error;
    if (!blame::BlameRunner::blameFile(options.file, options.rev, &result,
                                       &error)) {
        QTextStream(stderr) << "tortoiseblame: " << error.message << "\n";
        QMessageBox::critical(nullptr, QStringLiteral("tortoiseblame"), error.message);
        return 1;
    }

    MainWindow window;
    window.loadBlameResult(result);
    if (options.lineGiven)
        window.setTargetLine(options.line);
    window.show();
    return app.exec();
}
