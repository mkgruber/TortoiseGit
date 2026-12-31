#include <functional>

#include <QtTest>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStandardPaths>
#include <QTableView>
#include <QTableWidget>
#include <QTemporaryDir>

#include "gitservice.h"
#include "GraphDelegate.h"
#include "toollauncher.h"
#include "models/GraphModel.h"
#include "models/LogModel.h"
#include "models/StatusModel.h"
#include "dialogs/CommitDialog.h"
#include "dialogs/LogDialog.h"
#include "dialogs/ResolveDialog.h"
#include "dialogs/RevisionGraphDialog.h"

// Wave-B dialog suite: the Revision Graph dialog constructs and wires to the
// model offscreen, and the Log/Commit context-menu actions launch the
// satellite tools with the exact contract argv (fake binaries on PATH record
// their argv + working directory to a file). Modal message boxes are never
// driven from here: the paths they guard (missing tool, failed diff) are
// covered by tst_launcher at the launcher layer.
class tst_Dialogs3 : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    void revisionGraphDialogOffscreen();
    void revisionGraphDialogStartsAtRevision();
    void revisionGraphDialogEmptyRepo();
    void revisionGraphDialogDetailsPane();
    void revisionGraphDelegatePaintsGraph();

    void logDialogBlameWiring();
    void logDialogRevisionDiffWiring();
    void logDialogFileDiffWiring();
    void logDialogRevisionGraphAction();

    void commitDialogUdiffUnstagedWiring();
    void commitDialogUdiffStagedWiring();
    void commitDialogCompareImagesWiring();
    void resolveDialogTortoiseMergeWiring();

private:
    // Puts fake tortoise{blame,udiff,idiff} binaries on PATH; they write
    // their argv into a file under the fixture temp dir.
    void installFakeTools(const QString &toolName);
    // Reads the fake tool's argv output; false when the tool did not run.
    bool fakeToolOutput(QStringList *out, const QString &name);

    QString makeRepoWithHistory();   // A -> B -> C, file f.txt (+ g.txt on C)
    QString makeRepoWithImageFile(); // A: img.png committed, then modified in the work tree
    QString makeRepoWithConflict();
    static bool gitRun(const QString &dir, const QStringList &args);
    static bool writeFile(const QString &dir, const QString &name, const QString &content);
    static bool waitFor(std::function<bool()> predicate, int timeoutMs = 10000);

    std::unique_ptr<QTemporaryDir> m_temp;
    QString m_fakeOut;
};

void tst_Dialogs3::initTestCase()
{
    // Keep QStandardPaths-backed state out of the real user config directory.
    QStandardPaths::setTestModeEnabled(true);
}

void tst_Dialogs3::init()
{
    m_temp = std::make_unique<QTemporaryDir>();
    QVERIFY(m_temp->isValid());
}

void tst_Dialogs3::cleanup()
{
    m_temp.reset();
}

bool tst_Dialogs3::gitRun(const QString &dir, const QStringList &args)
{
    return GitService::runIn(dir, args).ok();
}

bool tst_Dialogs3::writeFile(const QString &dir, const QString &name, const QString &content)
{
    QFile file(QDir(dir).filePath(name));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    file.write(content.toUtf8());
    return true;
}

bool tst_Dialogs3::waitFor(std::function<bool()> predicate, int timeoutMs)
{
    QDeadlineTimer deadline(timeoutMs);
    while (!deadline.hasExpired()) {
        if (predicate())
            return true;
        QTest::qWait(20);
    }
    return predicate();
}

void tst_Dialogs3::installFakeTools(const QString &toolName)
{
    const QString binDir = m_temp->filePath(QStringLiteral("bin"));
    QVERIFY(QDir().mkpath(binDir));
    m_fakeOut = m_temp->filePath(QStringLiteral("fake-out.txt"));
    qputenv("TG_FAKE_OUT", m_fakeOut.toUtf8());

    QFile tool(QDir(binDir).filePath(toolName));
    QVERIFY(tool.open(QIODevice::WriteOnly | QIODevice::Text));
    tool.write("#!/bin/sh\n"
               "{ printf '%s\\n' \"$@\"; echo \"CWD:$PWD\"; } > \"$TG_FAKE_OUT\"\n");
    tool.close();
    QVERIFY(QFile::setPermissions(tool.fileName(),
                                   QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                   | QFileDevice::ExeOwner | QFileDevice::ReadGroup
                                   | QFileDevice::ExeGroup | QFileDevice::ReadOther
                                   | QFileDevice::ExeOther));

    // prepend to PATH (git and the real tools stay reachable)
    qputenv("PATH", (binDir + QLatin1Char(':') + qEnvironmentVariable("PATH")).toUtf8());
}

bool tst_Dialogs3::fakeToolOutput(QStringList *out, const QString &name)
{
    if (!waitFor([this]() {
        QFile out(m_fakeOut);
        if (!out.exists() || !out.open(QIODevice::ReadOnly))
            return false;
        return QString::fromUtf8(out.readAll()).contains(QLatin1String("CWD:"));
    })) {
        qWarning() << "fake tool did not run:" << name;
        return false;
    }
    QFile file(m_fakeOut);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    *out = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    return true;
}

QString tst_Dialogs3::makeRepoWithHistory()
{
    const QString dir = m_temp->filePath(QStringLiteral("repo"));
    if (!QDir().mkpath(dir))
        return QString();
    if (!gitRun(dir, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main")}))
        return QString();
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("T")});
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("t@t")});
    if (!writeFile(dir, QStringLiteral("f.txt"), QStringLiteral("one\n")))
        return QString();
    gitRun(dir, {QStringLiteral("add"), QStringLiteral(".")});
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("A")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("f.txt"), QStringLiteral("one\ntwo\n")))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("B")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("f.txt"), QStringLiteral("one\ntwo\nthree\n")))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("C")}))
        return QString();
    return dir;
}

QString tst_Dialogs3::makeRepoWithImageFile()
{
    const QString dir = m_temp->filePath(QStringLiteral("imgrepo"));
    if (!QDir().mkpath(dir))
        return QString();
    if (!gitRun(dir, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main")}))
        return QString();
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("T")});
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("t@t")});
    // a PNG file is binary-safe through the whole launcher path
    QFile png(QDir(dir).filePath(QStringLiteral("img.png")));
    if (!png.open(QIODevice::WriteOnly))
        return QString();
    png.write(QByteArray::fromHex("89504e470d0a1a0a"));
    png.close();
    gitRun(dir, {QStringLiteral("add"), QStringLiteral(".")});
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("png")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("other.txt"), QStringLiteral("dirty\n")))
        return QString();
    QFile worktree(QDir(dir).filePath(QStringLiteral("img.png")));
    if (!worktree.open(QIODevice::WriteOnly))
        return QString();
    worktree.write(QByteArray::fromHex("89504e470d0a1a0aff00"));
    worktree.close();
    return dir;
}

QString tst_Dialogs3::makeRepoWithConflict()
{
    const QString dir = m_temp->filePath(QStringLiteral("conflict-repo"));
    if (!QDir().mkpath(dir))
        return QString();
    if (!gitRun(dir, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main")}))
        return QString();
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("T")});
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("t@t")});
    if (!writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("base\n")))
        return QString();
    gitRun(dir, {QStringLiteral("add"), QStringLiteral(".")});
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("base")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("feature")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("theirs\n")))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("theirs")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("main")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("mine\n")))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("mine")}))
        return QString();
    GitService git(dir);
    git.merge(QStringLiteral("feature"), GitService::MergeStrategy::Default);
    return dir;
}

// ---- revision graph dialog --------------------------------------------------

void tst_Dialogs3::revisionGraphDialogOffscreen()
{
    const QString dir = makeRepoWithHistory();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    RevisionGraphDialog dialog(&git);

    QVERIFY(dialog.graphModel());
    QCOMPARE(dialog.graphModel()->rowCount(), 3);
    QCOMPARE(dialog.graphModel()->laneCount(), 1);
    QVERIFY(dialog.statusLabelText().contains(QStringLiteral("revision")));

    auto *table = dialog.findChild<QTableView *>(QStringLiteral("graphTable"));
    QVERIFY(table);
    QCOMPARE(table->model(), dialog.graphModel());
    // the graph column follows the lane count (horizontal scrolling beyond)
    QVERIFY(table->columnWidth(0) >= static_cast<int>(1) * 18);
    QVERIFY(table->itemDelegateForColumn(0));
}

void tst_Dialogs3::revisionGraphDialogStartsAtRevision()
{
    const QString dir = makeRepoWithHistory();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);

    const QString shaB = git.run({QStringLiteral("log"), QStringLiteral("--pretty=format:%H"),
                                  QStringLiteral("--grep"), QStringLiteral("^B$")}).stdOut.trimmed();
    QVERIFY(shaB.size() == 40);

    RevisionGraphDialog dialog(&git, shaB);
    auto *table = dialog.findChild<QTableView *>(QStringLiteral("graphTable"));
    QVERIFY(table);
    QCOMPARE(table->currentIndex().row(), dialog.graphModel()->rowForSha(shaB));

    // unknown revisions fall back to the head row instead of nothing
    RevisionGraphDialog fallback(&git, QStringLiteral("0123456789abcdef0123456789abcdef01234567"));
    auto *fallbackTable = fallback.findChild<QTableView *>(QStringLiteral("graphTable"));
    QVERIFY(fallbackTable);
    QCOMPARE(fallbackTable->currentIndex().row(), 0);
}

void tst_Dialogs3::revisionGraphDialogEmptyRepo()
{
    const QString dir = m_temp->filePath(QStringLiteral("empty"));
    QVERIFY(QDir().mkpath(dir));
    QVERIFY(gitRun(dir, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main")}));
    GitService git(dir);
    RevisionGraphDialog dialog(&git);
    QCOMPARE(dialog.graphModel()->rowCount(), 0);
    QCOMPARE(dialog.graphModel()->laneCount(), 0);
    QVERIFY(dialog.statusLabelText().contains(QStringLiteral("0 revision")));
}

void tst_Dialogs3::revisionGraphDialogDetailsPane()
{
    const QString dir = makeRepoWithHistory();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    RevisionGraphDialog dialog(&git);

    auto *table = dialog.findChild<QTableView *>(QStringLiteral("graphTable"));
    auto *message = dialog.findChild<QPlainTextEdit *>(QStringLiteral("messageView"));
    auto *changes = dialog.findChild<QTableWidget *>(QStringLiteral("changesTable"));
    QVERIFY(table && message && changes);

    // head row selected at construction: message + changed files shown
    QVERIFY(message->toPlainText().contains(QStringLiteral("C")));
    QCOMPARE(changes->rowCount(), 1);
    QVERIFY(changes->item(0, 1)->text().contains(QStringLiteral("f.txt")));

    // select another revision -> the details pane follows
    table->selectRow(2);
    QVERIFY(message->toPlainText().contains(QStringLiteral("A")));
    QCOMPARE(changes->rowCount(), 1);
}

// ---- Log dialog launcher wiring ---------------------------------------------

void tst_Dialogs3::revisionGraphDelegatePaintsGraph()
{
    const QString dir = makeRepoWithHistory();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    RevisionGraphDialog dialog(&git);

    auto *table = dialog.findChild<QTableView *>(QStringLiteral("graphTable"));
    auto *delegate = qobject_cast<GraphDelegate *>(table->itemDelegateForColumn(0));
    QVERIFY(delegate);
    GraphModel *model = dialog.graphModel();
    QVERIFY(model->rowCount() > 0);

    // Render the whole table through the delegate (every row's cell painted
    // with its own rectangle; cells stack up like the view lays them out).
    const int rowHeight = table->verticalHeader()->defaultSectionSize();
    QImage image(400, rowHeight * model->rowCount(), QImage::Format_ARGB32);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        QStyleOptionViewItem option;
        option.state = QStyle::State_Enabled;
        for (int row = 0; row < model->rowCount(); ++row) {
            for (int col = 0; col < model->columnCount(); ++col) {
                option.rect = QRect(col * 60, row * rowHeight, 60, rowHeight);
                delegate->paint(&painter, option, model->index(row, col));
            }
        }
    }

    // The graph column must actually have drawn lanes/nodes (not stay white)
    // and the text columns must have content too.
    int graphPixels = 0;
    int textPixels = 0;
    const int graphWidth = delegate->graphColumnWidth();
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (image.pixel(x, y) != QColor(Qt::white).rgb()) {
                if (x < graphWidth)
                    ++graphPixels;
                else
                    ++textPixels;
            }
        }
    }
    QVERIFY2(graphPixels > 20, "the graph column painted nothing");
    QVERIFY2(textPixels > 20, "the text columns painted nothing");
}

void tst_Dialogs3::logDialogBlameWiring()
{
    const QString dir = makeRepoWithHistory();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    installFakeTools(QStringLiteral("tortoiseblame"));

    LogDialog dialog(&git);
    QCOMPARE(dialog.logModel()->rowCount(), 3);
    const QString headSha = dialog.logModel()->entry(0).sha;

    // the details pane carries the revision's changed files; select one
    auto *changes = dialog.findChild<QTableWidget *>(QStringLiteral("changesTable"));
    QVERIFY(changes);
    QCOMPARE(changes->rowCount(), 1);
    changes->selectRow(0);

    QVERIFY(QMetaObject::invokeMethod(&dialog, "onBlameFile", Qt::DirectConnection));
    QStringList lines;
    QVERIFY(fakeToolOutput(&lines, QStringLiteral("tortoiseblame")));
    // section B1 argv, exactly: <file> --rev <rev>
    QCOMPARE(lines.size(), 4);
    QCOMPARE(lines.at(0), QStringLiteral("f.txt"));
    QCOMPARE(lines.at(1), QStringLiteral("--rev"));
    QCOMPARE(lines.at(2), headSha);
    QVERIFY(dialog.statusLabelText().contains(QStringLiteral("Blaming")));
}

void tst_Dialogs3::logDialogRevisionDiffWiring()
{
    const QString dir = makeRepoWithHistory();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    installFakeTools(QStringLiteral("tortoiseudiff"));

    LogDialog dialog(&git);

    QVERIFY(QMetaObject::invokeMethod(&dialog, "onShowChangesUnified", Qt::DirectConnection));
    QStringList lines;
    QVERIFY(fakeToolOutput(&lines, QStringLiteral("tortoiseudiff")));
    // section 5.3: tortoiseudiff <file> (temp diff file - see README)
    QCOMPARE(lines.size(), 2);
    const QString diffFile = lines.at(0);
    QVERIFY(diffFile.endsWith(QStringLiteral(".diff")));

    // the temp file holds the unified diff of the selected revision
    QFile f(diffFile);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QString diff = QString::fromUtf8(f.readAll());
    QVERIFY(diff.startsWith(QStringLiteral("diff --git")));
    QVERIFY(diff.contains(QStringLiteral("three")));
    QVERIFY(dialog.statusLabelText().contains(QStringLiteral("TortoiseUDiff")));
}

void tst_Dialogs3::logDialogFileDiffWiring()
{
    const QString dir = makeRepoWithHistory();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    installFakeTools(QStringLiteral("tortoiseudiff"));

    LogDialog dialog(&git);
    auto *changes = dialog.findChild<QTableWidget *>(QStringLiteral("changesTable"));
    QVERIFY(changes);
    changes->selectRow(0);

    QVERIFY(QMetaObject::invokeMethod(&dialog, "onShowFileChangesUnified", Qt::DirectConnection));
    QStringList lines;
    QVERIFY(fakeToolOutput(&lines, QStringLiteral("tortoiseudiff")));
    QCOMPARE(lines.size(), 2);
    QFile f(lines.at(0));
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QString diff = QString::fromUtf8(f.readAll());
    QVERIFY(diff.contains(QStringLiteral("a/f.txt")));
    QVERIFY(diff.contains(QStringLiteral("three")));
}

void tst_Dialogs3::logDialogRevisionGraphAction()
{
    const QString dir = makeRepoWithHistory();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);

    LogDialog dialog(&git);
    const QString headSha = dialog.logModel()->entry(0).sha;

    QVERIFY(QMetaObject::invokeMethod(&dialog, "onOpenRevisionGraph", Qt::DirectConnection));
    auto *graph = dialog.findChild<RevisionGraphDialog *>();
    QVERIFY(graph);
    QCOMPARE(graph->graphModel()->rowCount(), 3);
    QCOMPARE(graph->graphModel()->sha(graph->findChild<QTableView *>(QStringLiteral("graphTable"))
                                          ->currentIndex().row()), headSha);
    QVERIFY(graph->isVisible());
    QVERIFY(dialog.statusLabelText().contains(QStringLiteral("revision graph")));
}

// ---- Commit dialog launcher wiring ------------------------------------------

void tst_Dialogs3::commitDialogUdiffUnstagedWiring()
{
    const QString dir = makeRepoWithHistory();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    installFakeTools(QStringLiteral("tortoiseudiff"));

    // unstaged modification on top of the history
    QVERIFY(writeFile(dir, QStringLiteral("f.txt"), QStringLiteral("one\ntwo\nthree\nfour\n")));

    CommitDialog dialog(&git);
    auto *table = dialog.findChild<QTableView *>(QStringLiteral("fileTable"));
    QVERIFY(table);
    QCOMPARE(dialog.statusModel()->rowCount(), 1);

    // select the modified row (it is unstaged: staged toggle off)
    const QModelIndex index = dialog.statusModel()->index(0, 0);
    table->setCurrentIndex(index);
    QVERIFY(!dialog.statusModel()->entry(0).staged());

    QVERIFY(QMetaObject::invokeMethod(&dialog, "onViewDiffInUdiff", Qt::DirectConnection));
    QStringList lines;
    QVERIFY(fakeToolOutput(&lines, QStringLiteral("tortoiseudiff")));
    QCOMPARE(lines.size(), 2);
    QFile f(lines.at(0));
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QString diff = QString::fromUtf8(f.readAll());
    QVERIFY(diff.contains(QStringLiteral("four")));       // the work tree change
    QVERIFY(!diff.contains(QStringLiteral("--cached")));
    QVERIFY(dialog.findChild<QLabel *>(QStringLiteral("statusLabel"))
                ->text().contains(QStringLiteral("unstaged")));
}

void tst_Dialogs3::commitDialogUdiffStagedWiring()
{
    const QString dir = makeRepoWithHistory();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    installFakeTools(QStringLiteral("tortoiseudiff"));

    QVERIFY(writeFile(dir, QStringLiteral("f.txt"), QStringLiteral("one\ntwo\nthree\nfour\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("add"), QStringLiteral("f.txt")}));

    CommitDialog dialog(&git);
    auto *table = dialog.findChild<QTableView *>(QStringLiteral("fileTable"));
    QVERIFY(table);
    QCOMPARE(dialog.statusModel()->rowCount(), 1);
    const QModelIndex index = dialog.statusModel()->index(0, 0);
    table->setCurrentIndex(index);
    QVERIFY(dialog.statusModel()->entry(0).staged());

    QVERIFY(QMetaObject::invokeMethod(&dialog, "onViewDiffInUdiff", Qt::DirectConnection));
    QStringList lines;
    QVERIFY(fakeToolOutput(&lines, QStringLiteral("tortoiseudiff")));
    QCOMPARE(lines.size(), 2);
    QFile f(lines.at(0));
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QString diff = QString::fromUtf8(f.readAll());
    QVERIFY(diff.contains(QStringLiteral("four")));
    // the staged diff is against HEAD; the working tree file is not consulted
    QVERIFY(diff.contains(QStringLiteral("b/f.txt")));
    QVERIFY(dialog.findChild<QLabel *>(QStringLiteral("statusLabel"))
                ->text().contains(QStringLiteral("staged")));
}

void tst_Dialogs3::commitDialogCompareImagesWiring()
{
    const QString dir = makeRepoWithImageFile();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    installFakeTools(QStringLiteral("tortoiseidiff"));

    CommitDialog dialog(&git);
    auto *table = dialog.findChild<QTableView *>(QStringLiteral("fileTable"));
    QVERIFY(table);
    QVERIFY(dialog.statusModel()->rowCount() >= 1);

    // find the png row (the modified work-tree image is the interesting one)
    int pngRow = -1;
    for (int row = 0; row < dialog.statusModel()->rowCount(); ++row) {
        if (dialog.statusModel()->entry(row).path == QStringLiteral("img.png"))
            pngRow = row;
    }
    QVERIFY(pngRow >= 0);
    table->setCurrentIndex(dialog.statusModel()->index(pngRow, 0));

    QVERIFY(QMetaObject::invokeMethod(&dialog, "onCompareImages", Qt::DirectConnection));
    QStringList lines;
    QVERIFY(fakeToolOutput(&lines, QStringLiteral("tortoiseidiff")));
    // section 5.3 argv: tortoiseidiff <head> <worktree>
    QCOMPARE(lines.size(), 3);
    const QString headFile = lines.at(0);
    const QString worktreeFile = lines.at(1);
    QVERIFY(headFile.endsWith(QStringLiteral(".png")));
    QVERIFY(worktreeFile.endsWith(QStringLiteral("/img.png")));

    // the extracted HEAD version is byte-identical to the committed png
    QFile head(headFile);
    QVERIFY(head.open(QIODevice::ReadOnly));
    QCOMPARE(head.readAll(), QByteArray::fromHex("89504e470d0a1a0a"));
    QVERIFY(dialog.findChild<QLabel *>(QStringLiteral("statusLabel"))
                ->text().contains(QStringLiteral("TortoiseIDiff")));
}

void tst_Dialogs3::resolveDialogTortoiseMergeWiring()
{
    const QString dir = makeRepoWithConflict();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    installFakeTools(QStringLiteral("tortoisemerge"));
    GitService git(dir);
    ResolveDialog dialog(&git);

    auto *button = dialog.findChild<QPushButton *>(QStringLiteral("tortoisemergeButton"));
    QVERIFY(button);
    QVERIFY(button->isEnabled());
    button->click();

    QStringList lines;
    QVERIFY(fakeToolOutput(&lines, QStringLiteral("tortoisemerge")));
    QCOMPARE(lines.size(), 9);
    QCOMPARE(lines.at(0), QStringLiteral("--base"));
    QCOMPARE(lines.at(2), QStringLiteral("--mine"));
    QCOMPARE(lines.at(4), QStringLiteral("--theirs"));
    QCOMPARE(lines.at(6), QStringLiteral("--merged"));
    QCOMPARE(lines.at(7), QDir(dir).filePath(QStringLiteral("file.txt")));
    QCOMPARE(lines.at(8), QStringLiteral("CWD:") + dir);

    const QByteArray expected[] = {QByteArray("base\n"), QByteArray("mine\n"), QByteArray("theirs\n")};
    for (int i = 0; i < 3; ++i) {
        QFile file(lines.at(1 + i * 2));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), expected[i]);
    }
    QVERIFY(dialog.findChild<QLabel *>(QStringLiteral("statusLabel"))
                ->text().contains(QStringLiteral("TortoiseMerge")));
    bool ok = false;
    QCOMPARE(git.unmergedFiles(&ok).size(), 1);
    QVERIFY(ok);
}

QTEST_MAIN(tst_Dialogs3)
#include "tst_dialogs3.moc"
