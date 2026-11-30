// tortoisemerge — cross-platform TortoiseMerge (3-way merge conflict editor).
//
// §C1 CLI contract (TASK-WAVEC.md, binding):
//   tortoisemerge --base <base> --mine <mine> --theirs <theirs> --merged <merged>
//   tortoisemerge <left> <right> --merged <merged>          (2-way mode)
//
//   3-way conflict resolution: git merge-file computes the merge; conflicts
//   are resolved in the editor; Save writes the resolution to <merged>.
//   2-way mode merges left and right against an empty base (git union
//   semantics; no Base pane).
//
//   Exit codes:
//     0  resolution saved to <merged>
//     1  error OR user aborted without saving (git mergetool with
//        trustExitCode=true treats non-zero as unresolved)
//     2  usage error
//   Binary input files are refused (exit 1, no binary merging).
//
// `--selftest [the same arguments]` is an internal, additive test hook
// (precedent: the port/udiff and port/blame tools): it runs the complete
// pipeline offscreen, prints a deterministic summary ("merge-selftest: ..."
// lines) and exits 0/1. Without input files it uses the embedded sample.
// Two additional scripting flags are only valid together with --selftest:
//   --pick mine|theirs|base   resolve every conflict that way first
//                             (drives the same code path as the buttons)
//   --save                    perform the real save+close path (exit 0/1)
//   --abort                   perform the real close-without-saving path
//                             (exit 1 + "aborted, resolution not saved")
// --help and --version are supported; `--` ends option parsing.

#include <QApplication>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QTextStream>

#include <utility>

#include "mainwindow.h"
#include "mergeloader.h"
#include "mergemodel.h"
#include "mergepane.h"
#include "samplefiles.h"

#ifndef TORTOISEMERGE_VERSION
#define TORTOISEMERGE_VERSION "0.1.0"
#endif

namespace {

void printUsage()
{
    QTextStream out(stdout);
    out << "Usage: tortoisemerge --base <base> --mine <mine> --theirs <theirs> --merged <merged>\n"
        << "       tortoisemerge <left> <right> --merged <merged>   (2-way mode)\n"
        << "  Resolves a 3-way merge conflict and writes the result to <merged>.\n"
        << "  2-way mode merges two files against an empty base (union semantics).\n\n"
        << "Options:\n"
        << "  --base <file>      the common ancestor (3-way mode)\n"
        << "  --mine <file>      your side of the conflict\n"
        << "  --theirs <file>    the other side of the conflict\n"
        << "  --merged <file>    where the resolution is written (required)\n"
        << "  --help             show this help\n"
        << "  --version          show version information\n"
        << "  --selftest [...]   internal: run the pipeline offscreen and print a summary;\n"
        << "                     optionally with --pick mine|theirs|base, --save or --abort\n\n"
        << "Exit codes: 0 resolution saved to <merged>, 1 error or aborted without\n"
        << "saving (git mergetool: unresolved), 2 usage error.\n";
}

struct Options
{
    QString base;
    QString mine;
    QString theirs;
    QString merged;
    QStringList positional;
    bool selftest = false;
    QString pick;      // mine/theirs/base (only with --selftest)
    bool save = false;  // only with --selftest
    bool abort = false; // only with --selftest
    bool baseGiven = false;
    bool mineGiven = false;
    bool theirsGiven = false;
    bool mergedGiven = false;
};

// Parses argv. Returns 0 when help/version was printed, 2 on usage error
// (*error filled), -1 to continue.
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
            QTextStream(stdout) << "tortoisemerge " << TORTOISEMERGE_VERSION << "\n";
            return 0;
        }
        if (!endOfOptions && arg == QLatin1String("--selftest")) {
            options->selftest = true;
            continue;
        }
        if (!endOfOptions && arg == QLatin1String("--pick")) {
            if (k + 1 >= args.size()) {
                *error = QStringLiteral("--pick requires an argument (mine|theirs|base)");
                return 2;
            }
            options->pick = args.at(++k);
            continue;
        }
        if (!endOfOptions && arg == QLatin1String("--save")) {
            options->save = true;
            continue;
        }
        if (!endOfOptions && arg == QLatin1String("--abort")) {
            options->abort = true;
            continue;
        }
        if (!endOfOptions && arg == QLatin1String("--base")) {
            if (k + 1 >= args.size()) {
                *error = QStringLiteral("--base requires a file argument");
                return 2;
            }
            options->base = args.at(++k);
            options->baseGiven = true;
            continue;
        }
        if (!endOfOptions && arg == QLatin1String("--mine")) {
            if (k + 1 >= args.size()) {
                *error = QStringLiteral("--mine requires a file argument");
                return 2;
            }
            options->mine = args.at(++k);
            options->mineGiven = true;
            continue;
        }
        if (!endOfOptions && arg == QLatin1String("--theirs")) {
            if (k + 1 >= args.size()) {
                *error = QStringLiteral("--theirs requires a file argument");
                return 2;
            }
            options->theirs = args.at(++k);
            options->theirsGiven = true;
            continue;
        }
        if (!endOfOptions && arg == QLatin1String("--merged")) {
            if (k + 1 >= args.size()) {
                *error = QStringLiteral("--merged requires a file argument");
                return 2;
            }
            options->merged = args.at(++k);
            options->mergedGiven = true;
            continue;
        }
        if (!endOfOptions && arg.startsWith(QLatin1Char('-'))) {
            *error = QStringLiteral("unknown option '%1'").arg(arg);
            return 2;
        }
        options->positional.append(arg);
    }

    if (options->pick == QLatin1String("mine") || options->pick == QLatin1String("theirs")
        || options->pick == QLatin1String("base")) {
        if (!options->selftest) {
            *error = QStringLiteral("--pick is only valid together with --selftest");
            return 2;
        }
    } else if (!options->pick.isEmpty()) {
        *error = QStringLiteral("invalid --pick value '%1' (expected mine|theirs|base)")
                     .arg(options->pick);
        return 2;
    }
    if (options->save && !options->selftest) {
        *error = QStringLiteral("--save is only valid together with --selftest");
        return 2;
    }
    if (options->abort && !options->selftest) {
        *error = QStringLiteral("--abort is only valid together with --selftest");
        return 2;
    }
    if (options->save && options->abort) {
        *error = QStringLiteral("--save and --abort are mutually exclusive");
        return 2;
    }

    const bool anyNamedInput = options->baseGiven || options->mineGiven || options->theirsGiven;
    if (anyNamedInput) {
        if (!options->positional.isEmpty()) {
            *error = QStringLiteral(
                "positional file arguments cannot be combined with --base/--mine/--theirs");
            return 2;
        }
        if (!options->baseGiven || !options->mineGiven || !options->theirsGiven) {
            *error = QStringLiteral(
                "3-way mode requires all of --base, --mine and --theirs");
            return 2;
        }
    } else if (!options->positional.isEmpty()) {
        if (options->positional.size() != 2) {
            *error = QStringLiteral(
                "2-way mode takes exactly two file arguments (<left> <right>)");
            return 2;
        }
    }
    if (!options->mergedGiven) {
        if (options->selftest && !anyNamedInput && options->positional.isEmpty()) {
            return -1; // embedded sample provides its own merged path
        }
        *error = QStringLiteral("--merged is required (where the resolution is written)");
        return 2;
    }
    return -1;
}

void writeSampleFile(QTemporaryDir *dir, const QString &name, const char *content)
{
    QFile file(dir->filePath(name));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        qFatal("selftest: cannot write the embedded sample file");
    file.write(content);
    file.close();
}

QString shortSha(const QString &text)
{
    const QByteArray hash =
        QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha1).toHex();
    return QString::fromLatin1(hash.left(8));
}

QString escapedForDump(const QString &text)
{
    QString out = text;
    out.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
    out.replace(QLatin1Char('"'), QLatin1String("\\\""));
    out.replace(QLatin1Char('\n'), QLatin1String("\\n"));
    out.replace(QLatin1Char('\t'), QLatin1String("\\t"));
    if (out.size() > 120)
        out = out.left(120) + QStringLiteral("...");
    return out;
}

int printAborted()
{
    // The single observable "aborted" status line (§C1): exit 1 without a
    // save means the conflict stays unresolved for git mergetool.
    QTextStream(stderr) << "tortoisemerge: aborted, resolution not saved\n";
    return 1;
}

int runSelftest(const Options &options)
{
    QTextStream err(stderr);

    QString basePath = options.base;
    QString minePath = options.mine;
    QString theirsPath = options.theirs;
    QString mergedPath = options.merged;
    bool twoWay = false;

    QTemporaryDir tempDir;
    if (minePath.isEmpty() && theirsPath.isEmpty() && basePath.isEmpty()
        && options.positional.isEmpty()) {
        if (!tempDir.isValid())
            qFatal("selftest: cannot create a temporary directory");
        writeSampleFile(&tempDir, QLatin1String(merge::samplefiles::kSampleBaseName),
                        merge::samplefiles::kSampleBase);
        writeSampleFile(&tempDir, QLatin1String(merge::samplefiles::kSampleMineName),
                        merge::samplefiles::kSampleMine);
        writeSampleFile(&tempDir, QLatin1String(merge::samplefiles::kSampleTheirsName),
                        merge::samplefiles::kSampleTheirs);
        basePath = tempDir.filePath(QLatin1String(merge::samplefiles::kSampleBaseName));
        minePath = tempDir.filePath(QLatin1String(merge::samplefiles::kSampleMineName));
        theirsPath =
            tempDir.filePath(QLatin1String(merge::samplefiles::kSampleTheirsName));
        if (mergedPath.isEmpty())
            mergedPath =
                tempDir.filePath(QLatin1String(merge::samplefiles::kSampleMergedName));
    } else if (options.positional.size() == 2) {
        twoWay = true;
        minePath = options.positional.at(0);
        theirsPath = options.positional.at(1);
    }

    merge::MergeSession session;
    QString loadError;
    if (!merge::MergeLoader::load(minePath, basePath, theirsPath, mergedPath, twoWay,
                                  &session, &loadError)) {
        err << "tortoisemerge: " << loadError << "\n";
        return 1;
    }

    merge::MainWindow window(session);
    window.show();
    for (int k = 0; k < 3; ++k)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    window.nextConflict();
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);

    QTextStream out(stdout);
    out << "merge-selftest: mode=" << (session.twoWay ? "2-way" : "3-way") << "\n"
        << "merge-selftest: base=\"" << QDir::toNativeSeparators(session.basePath)
        << "\" mine=\"" << QDir::toNativeSeparators(session.minePath)
        << "\" theirs=\"" << QDir::toNativeSeparators(session.theirsPath)
        << "\" merged=\"" << QDir::toNativeSeparators(session.mergedPath) << "\"\n"
        << "merge-selftest: marker-size=" << session.markerSize
        << " git-conflicts=" << session.gitConflictCount
        << " model-conflicts=" << session.model.conflictCount()
        << " model-unresolved=" << session.model.unresolvedCount() << "\n"
        << "merge-selftest: eol=" << (session.eolStyle == merge::EolStyle::Crlf ? "crlf" : "lf")
        << " utf8=" << (session.utf8 ? 1 : 0) << "\n";
    for (int k = 0; k < session.model.conflictCount(); ++k) {
        const merge::Conflict &conflict = session.model.conflict(k);
        out << "merge-selftest: conflict[" << k << "]"
            << " start=" << (conflict.rawStart + 1)
            << " lines=mine:" << conflict.mineLines.size()
            << ",base:" << conflict.baseLines.size()
            << ",theirs:" << conflict.theirsLines.size()
            << " labels=\"" << escapedForDump(conflict.mineLabel) << "\",\""
            << escapedForDump(conflict.baseLabel) << "\",\""
            << escapedForDump(conflict.theirsLabel) << "\""
            << " resolution=" << merge::resolutionName(conflict.resolution) << "\n";
    }

    merge::MergeModel modelCopy = session.model;
    if (!options.pick.isEmpty()) {
        const merge::Resolution resolution =
            options.pick == QLatin1String("mine")     ? merge::Resolution::Mine
            : options.pick == QLatin1String("theirs") ? merge::Resolution::Theirs
                                                      : merge::Resolution::Base;
        int guard = 0;
        while (window.remainingConflicts() > 0 && guard++ < 10000)
            window.resolveCurrent(resolution);
        for (int k = 0; k < modelCopy.conflictCount(); ++k)
            modelCopy.setResolution(k, resolution);
    }

    const QString paneText = window.mergedPane()->content();
    const QString composed = modelCopy.normalizedMergedText();
    out << "merge-selftest: pane-remaining=" << window.remainingConflicts()
        << " pane-resolved=" << window.resolvedCount() << "\n"
        << "merge-selftest: composed-sha=" << shortSha(composed)
        << " pane-sha=" << shortSha(paneText)
        << " composed-lines=" << merge::MergeModel::splitLines(composed).size()
        << " pane-lines=" << merge::MergeModel::splitLines(paneText).size() << "\n";
    if (composed != paneText) {
        err << "tortoisemerge: selftest mismatch: model composition differs from the "
               "editor pane\n"
            << "  model: \"" << escapedForDump(composed) << "\"\n"
            << "  pane:  \"" << escapedForDump(paneText) << "\"\n";
        return 1;
    }

    if (options.save) {
        window.saveAndClose();
        if (window.outcome() != merge::MainWindow::Outcome::Saved) {
            err << "tortoisemerge: selftest --save did not save\n";
            return 1;
        }
        out << "merge-selftest: saved=\"" << QDir::toNativeSeparators(session.mergedPath)
            << "\"\n";
        return 0;
    }
    if (options.abort) {
        window.discardAndClose();
        if (window.outcome() != merge::MainWindow::Outcome::Aborted) {
            err << "tortoisemerge: selftest --abort did not abort\n";
            return 1;
        }
        return printAborted();
    }
    return 0;
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("tortoisemerge"));
    QApplication::setApplicationVersion(QLatin1String(TORTOISEMERGE_VERSION));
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
        QTextStream(stderr) << "tortoisemerge: " << usageError << "\n";
        printUsage();
        return 2;
    }

    if (options.selftest)
        return runSelftest(options);

    bool twoWay = false;
    QString minePath = options.mine;
    QString theirsPath = options.theirs;
    if (!options.positional.isEmpty()) {
        twoWay = true;
        minePath = options.positional.at(0);
        theirsPath = options.positional.at(1);
    }

    merge::MergeSession session;
    QString loadError;
    if (!merge::MergeLoader::load(minePath, options.base, theirsPath, options.merged,
                                  twoWay, &session, &loadError)) {
        QTextStream(stderr) << "tortoisemerge: " << loadError << "\n";
        QMessageBox::critical(nullptr, QStringLiteral("tortoisemerge"), loadError);
        return 1;
    }

    merge::MainWindow window(session);
    window.show();
    const int execResult = app.exec();
    if (window.outcome() == merge::MainWindow::Outcome::Saved)
        return 0;
    Q_UNUSED(execResult);
    return printAborted();
}
