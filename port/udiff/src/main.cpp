// tortoiseudiff — cross-platform TortoiseUDiff (unified diff viewer).
//
// Launcher contract (ROADMAP-PHASE2.md section 5.3):
//   tortoiseudiff [file|-]
//     file  display this .diff/.patch file
//     -     read the diff from standard input
//     (no arguments)  show a file picker
// Exit codes: 0 ok, 1 input error, 2 usage error.
//
// `--selftest [file|-]` is an internal test hook: it parses, renders the
// window offscreen and prints a model summary instead of running the event
// loop (used by the offscreen smoke tests / CI).

#include <QApplication>
#include <QCoreApplication>
#include <QFile>
#include <QFileDevice>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QStringList>
#include <QTextStream>

#include "diffmodel.h"
#include "mainwindow.h"

#ifndef TORTOISEUDIFF_VERSION
#define TORTOISEUDIFF_VERSION "0.1.0"
#endif

namespace {

// A small but complete multi-file diff used by `--selftest` when no input is
// given (modified file with two hunks, new file, rename, binary).
const char kSampleDiff[] =
    "diff --git a/src/main.cpp b/src/main.cpp\n"
    "index 1a2b3c4..5d6e7f8 100644\n"
    "--- a/src/main.cpp\n"
    "+++ b/src/main.cpp\n"
    "@@ -1,6 +1,7 @@\n"
    " #include <iostream>\n"
    " \n"
    " int main()\n"
    " {\n"
    "-    std::cout << \"hello\" << std::endl;\n"
    "+    std::cout << \"hello world\" << std::endl;\n"
    "+    return 0;\n"
    " }\n"
    "@@ -10,4 +10,4 @@ void helper()\n"
    " void helper()\n"
    " {\n"
    "-    doStuff();\n"
    "+    doOtherStuff();\n"
    " }\n"
    "diff --git a/src/new.cpp b/src/new.cpp\n"
    "new file mode 100644\n"
    "index 0000000..a1b2c3d\n"
    "--- /dev/null\n"
    "+++ b/src/new.cpp\n"
    "@@ -0,0 +1,4 @@\n"
    "+#include \"new.h\"\n"
    "+\n"
    "+void NewClass::run() {}\n"
    "+\n"
    "diff --git a/src/old_name.cpp b/src/renamed.cpp\n"
    "similarity index 90%\n"
    "rename from src/old_name.cpp\n"
    "rename to src/renamed.cpp\n"
    "index 1122334..5566778 100644\n"
    "--- a/src/old_name.cpp\n"
    "+++ b/src/renamed.cpp\n"
    "@@ -2,4 +2,4 @@ int renamed()\n"
    " int renamed()\n"
    " {\n"
    "-    return 1;\n"
    "+    return 2;\n"
    " }\n"
    "diff --git a/img/logo.png b/img/logo.png\n"
    "index 8899aab..ccbbee0 100644\n"
    "Binary files a/img/logo.png and b/img/logo.png differ\n";

void printUsage()
{
    QTextStream out(stdout);
    out << "Usage: tortoiseudiff [file|-]\n"
        << "  Displays a unified diff (.diff / .patch), or standard input with '-'.\n"
        << "  Without arguments a file picker is shown.\n\n"
        << "Options:\n"
        << "  --help                show this help\n"
        << "  --version             show version information\n"
        << "  --selftest [file|-]   internal: parse + render offscreen, print model summary\n\n"
        << "Exit codes: 0 ok, 1 input error, 2 usage error.\n";
}

bool readAll(const QString &path, QString *text, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot open '%1': %2").arg(path, file.errorString());
        return false;
    }
    const QByteArray raw = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        *error = QStringLiteral("cannot read '%1': %2").arg(path, file.errorString());
        return false;
    }
    *text = QString::fromUtf8(raw);
    return true;
}

int runSelftest(const QString &path, bool fromStdin)
{
    QString text;
    QString title;
    if (fromStdin) {
        QFile in;
        if (!in.open(stdin, QIODevice::ReadOnly)) {
            QTextStream(stdout) << "udiff-selftest: ERROR: cannot read standard input\n";
            return 1;
        }
        text = QString::fromUtf8(in.readAll());
        in.close();
        title = QStringLiteral("(standard input)");
    } else if (path.isEmpty()) {
        text = QString::fromUtf8(kSampleDiff, int(sizeof(kSampleDiff) - 1));
        title = QStringLiteral("(embedded sample)");
    } else {
        QString error;
        if (!readAll(path, &text, &error)) {
            QTextStream(stdout) << "udiff-selftest: ERROR: " << error << "\n";
            return 1;
        }
        title = QFileInfo(path).fileName();
    }

    const udiff::DiffModel model = udiff::DiffModel::parse(text);

    MainWindow window;
    window.loadDiffText(text, title);
    window.show();
    for (int k = 0; k < 3; ++k)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);

    // Exercise navigation offscreen, then reset to the first file.
    if (window.fileCount() > 1)
        window.selectFile(1);
    window.gotoNextHunk();
    window.gotoPrevHunk();
    window.selectFile(0);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);

    QTextStream out(stdout);
    const QString first =
        model.files.isEmpty() ? QString() : model.files.first().displayPath;
    out << "udiff-selftest: files=" << model.fileCount()
        << " hunks=" << model.hunkCount()
        << " lines=" << model.lineCount()
        << " issues=" << model.issues.size()
        << " first=\"" << first << "\"\n";
    for (int k = 0; k < model.fileCount(); ++k) {
        const udiff::FileDiff &f = model.files.at(k);
        out << "udiff-selftest: file[" << k << "] path=\"" << f.displayPath
            << "\" hunks=" << f.hunks.size()
            << " lines=" << f.lineCount()
            << " binary=" << (f.isBinary ? 1 : 0)
            << " rename=" << (f.isRename ? 1 : 0) << "\n";
    }
    return 0;
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("tortoiseudiff"));
    QApplication::setApplicationVersion(QLatin1String(TORTOISEUDIFF_VERSION));
    QApplication::setOrganizationName(QStringLiteral("TortoiseGit"));

    QStringList args;
    for (int k = 1; k < argc; ++k)
        args.append(QString::fromLocal8Bit(argv[k]));

    QString fileArg;
    bool stdinMode = false;
    bool selftest = false;
    for (const QString &arg : args) {
        if (arg == QLatin1String("--help") || arg == QLatin1String("-h")) {
            printUsage();
            return 0;
        }
        if (arg == QLatin1String("--version")) {
            QTextStream(stdout) << "tortoiseudiff " << TORTOISEUDIFF_VERSION << "\n";
            return 0;
        }
        if (arg == QLatin1String("--selftest")) {
            selftest = true;
            continue;
        }
        if (arg == QLatin1String("-")) {
            stdinMode = true;
            continue;
        }
        if (arg.startsWith(QLatin1Char('-'))) {
            QTextStream(stderr) << "tortoiseudiff: unknown option '" << arg << "'\n";
            printUsage();
            return 2;
        }
        if (!fileArg.isEmpty()) {
            QTextStream(stderr) << "tortoiseudiff: only one input can be given\n";
            return 2;
        }
        fileArg = arg;
    }

    if (selftest)
        return runSelftest(fileArg, stdinMode);

    MainWindow window;
    if (stdinMode) {
        if (!window.readStdinDiff()) {
            QMessageBox::critical(nullptr, QStringLiteral("tortoiseudiff"),
                                  window.lastError());
            return 1;
        }
    } else if (!fileArg.isEmpty()) {
        if (!window.loadDiffFile(fileArg)) {
            QMessageBox::critical(nullptr, QStringLiteral("tortoiseudiff"),
                                  window.lastError());
            return 1;
        }
    } else {
        const QString path = QFileDialog::getOpenFileName(
            nullptr, QStringLiteral("Open diff file"), QString(),
            QStringLiteral("Diffs (*.diff *.patch);;All files (*)"));
        if (path.isEmpty())
            return 0; // user cancelled the picker
        if (!window.loadDiffFile(path)) {
            QMessageBox::critical(nullptr, QStringLiteral("tortoiseudiff"),
                                  window.lastError());
            return 1;
        }
    }

    window.show();
    return app.exec();
}
