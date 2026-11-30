#include <QtTest>
#include <QListWidget>
#include <QPlainTextEdit>

#include "diffview.h"
#include "mainwindow.h"

// Offscreen widget tests: construct the real MainWindow with a loaded model,
// show it under QT_QPA_PLATFORM=offscreen, and exercise file selection,
// hunk/file navigation, find, and the read-only view.

namespace {

const char kSample[] =
    "diff --git a/one.txt b/one.txt\n"
    "index 1111111..2222222 100644\n"
    "--- a/one.txt\n"
    "+++ b/one.txt\n"
    "@@ -1,3 +1,3 @@\n"
    " keep me\n"
    "-old line\n"
    "+new line\n"
    " trailing context\n"
    "diff --git a/two.txt b/two.txt\n"
    "index 3333333..4444444 100644\n"
    "--- a/two.txt\n"
    "+++ b/two.txt\n"
    "@@ -1,3 +1,3 @@\n"
    " same\n"
    "-changed\n"
    "+CHANGED with doOtherStuff marker\n"
    " end\n";

} // namespace

class TestUdiffWidget : public QObject
{
    Q_OBJECT

private slots:
    void constructsAndLoadsModel();
    void navigationBetweenFilesAndHunks();
    void findAcrossFiles();
    void viewIsReadOnlyAndHasContent();
    void malformedInputStillRenders();
};

void TestUdiffWidget::constructsAndLoadsModel()
{
    MainWindow window;
    QVERIFY(window.loadDiffText(QString::fromLatin1(kSample), QStringLiteral("sample.diff")));
    window.show();

    QCOMPARE(window.fileCount(), 2);
    QCOMPARE(window.hunkCount(), 2); // whole-model view: both files' hunks
    QCOMPARE(window.currentFileIndex(), 0);
    QVERIFY(window.model().issues.isEmpty());
    QVERIFY(window.windowTitle().contains(QStringLiteral("sample.diff")));
    QVERIFY(window.windowTitle().contains(QStringLiteral("TortoiseUDiff")));

    QCoreApplication::processEvents();
    QVERIFY(window.selectFile(1));
    QCOMPARE(window.currentFileIndex(), 1);
    QCoreApplication::processEvents();
}

void TestUdiffWidget::navigationBetweenFilesAndHunks()
{
    MainWindow window;
    window.loadDiffText(QString::fromLatin1(kSample), QStringLiteral("sample.diff"));
    window.show();
    QCoreApplication::processEvents();

    // Hunk navigation (F8/Shift+F8 semantics) across file boundaries.
    QCOMPARE(window.currentHunkIndex(), -1); // cursor at document start
    QVERIFY(window.gotoHunk(0));
    QCOMPARE(window.currentHunkIndex(), 0);
    QCOMPARE(window.currentFileIndex(), 0);
    QVERIFY(window.gotoHunk(1)); // hunk of the second file
    QCOMPARE(window.currentFileIndex(), 1);
    window.gotoNextHunk(); // was the last hunk: stays
    QCOMPARE(window.currentHunkIndex(), 1);
    window.gotoPrevHunk();
    QCOMPARE(window.currentHunkIndex(), 0);
    window.gotoPrevHunk(); // first hunk: stays
    QCOMPARE(window.currentHunkIndex(), 0);
    QVERIFY(!window.gotoHunk(7));

    // File navigation (Ctrl+PgUp/PgDown semantics).
    window.gotoNextFile();
    QCOMPARE(window.currentFileIndex(), 1);
    window.gotoNextFile(); // no more files: stays
    QCOMPARE(window.currentFileIndex(), 1);
    window.gotoPrevFile();
    QCOMPARE(window.currentFileIndex(), 0);
    window.gotoPrevFile(); // no previous: stays
    QCOMPARE(window.currentFileIndex(), 0);

    QVERIFY(!window.selectFile(-1));
    QVERIFY(!window.selectFile(99));
}

void TestUdiffWidget::findAcrossFiles()
{
    MainWindow window;
    window.loadDiffText(QString::fromLatin1(kSample), QStringLiteral("sample.diff"));
    window.show();
    QCoreApplication::processEvents();

    window.setFindBarVisible(true);
    // The needle lives in the second file: the single-document view finds it
    // and the file list follows.
    QVERIFY(window.findNext(QStringLiteral("doOtherStuff"), false));
    QCOMPARE(window.currentFileIndex(), 1);
    QCOMPARE(window.currentHunkIndex(), 1);
    QVERIFY(!window.findNext(QStringLiteral("absent-needle-42"), false));

    // Case sensitivity is honored ("Changed" never occurs literally).
    QVERIFY(window.findNext(QStringLiteral("CHANGED"), false));
    QVERIFY(!window.findNext(QStringLiteral("Changed"), true));
    QVERIFY(window.findNext(QStringLiteral("changed"), false));

    // Backwards search reaches the first file without crashing.
    QVERIFY(window.findPrev(QStringLiteral("keep me"), false));
    QCOMPARE(window.currentFileIndex(), 0);
}

void TestUdiffWidget::viewIsReadOnlyAndHasContent()
{
    MainWindow window;
    window.loadDiffText(QString::fromLatin1(kSample), QStringLiteral("sample.diff"));
    window.show();

    DiffView *view = window.diffView();
    QVERIFY(view->isReadOnly());
    QVERIFY(view->document()->characterCount() > 10);
    QCOMPARE(view->lineWrapMode(), QPlainTextEdit::NoWrap);
    QCOMPARE(view->fileCount(), 2);
    QCOMPARE(view->hunkCount(), 2);

    QCoreApplication::processEvents();
}

void TestUdiffWidget::malformedInputStillRenders()
{
    MainWindow window;
    window.loadDiffText(QStringLiteral("complete garbage\nstill garbage\n"),
                        QStringLiteral("garbage.diff"));
    window.show();
    QCoreApplication::processEvents();
    QVERIFY(window.fileCount() >= 1);
    QVERIFY(!window.model().issues.isEmpty());
    QVERIFY(!window.diffView()->document()->isEmpty());
}

QTEST_MAIN(TestUdiffWidget)
#include "tst_widget.moc"
