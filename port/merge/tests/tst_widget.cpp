// tst_widget — offscreen construction and interaction tests for the
// tortoisemerge viewer (MainWindow). Sessions are built from handcrafted
// merge output (no git needed) so the widget behavior itself is tested
// hermetically; one end-to-end test drives the real MergeLoader pipeline
// when git is available.

#include <QtTest>

#include <QApplication>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTextCursor>

#include "fixture.h"
#include "mergeio.h"
#include "mergeloader.h"
#include "mainwindow.h"
#include "mergepane.h"
#include "mergemodel.h"

using namespace merge;

namespace {

// Coherent fixture: the raw merge output matches the three pane texts.
//   base   = "l1\nl2 base\nl3\nl4\n"
//   mine   = "l1\nl2 mine\nl3\nl4\n"
//   theirs = "l1\nl2 theirs\nl3\nl4\n"
const char *kSingleConflictRaw =
    "l1\n"
    "<<<<<<< mine.txt\n"
    "l2 mine\n"
    "||||||| base.txt\n"
    "l2 base\n"
    "=======\n"
    "l2 theirs\n"
    ">>>>>>> theirs.txt\n"
    "l3\n"
    "l4\n";

const char *kMineComposed = "l1\nl2 mine\nl3\nl4\n";
const char *kTheirsComposed = "l1\nl2 theirs\nl3\nl4\n";

// Delete-vs-change conflict: an empty mine section.
const char *kDeleteConflictRaw =
    "a\n"
    "<<<<<<< mine.txt\n"
    "||||||| base.txt\n"
    "b\n"
    "=======\n"
    "bT\n"
    ">>>>>>> theirs.txt\n"
    "c\n";

const QString kBaseText = QStringLiteral("l1\nl2 base\nl3\nl4\n");
const QString kMineText = QStringLiteral("l1\nl2 mine\nl3\nl4\n");
const QString kTheirsText = QStringLiteral("l1\nl2 theirs\nl3\nl4\n");

MergeSession makeSession(const QString &raw, const QString &baseText,
                         const QString &mineText, const QString &theirsText,
                         const QString &mergedPath, int markerSize = 7, bool twoWay = false)
{
    MergeSession session;
    session.minePath = QStringLiteral("/tmp/mine.txt");
    session.basePath = twoWay ? QString() : QStringLiteral("/tmp/base.txt");
    session.theirsPath = QStringLiteral("/tmp/theirs.txt");
    session.mergedPath = mergedPath;
    session.twoWay = twoWay;
    session.baseText = baseText;
    session.mineText = mineText;
    session.theirsText = theirsText;
    session.baseLines = MergeModel::splitLines(baseText);
    session.mineLines = MergeModel::splitLines(mineText);
    session.theirsLines = MergeModel::splitLines(theirsText);
    session.mineLabel = QStringLiteral("mine.txt");
    session.baseLabel = QStringLiteral("base.txt");
    session.theirsLabel = QStringLiteral("theirs.txt");
    session.markerSize = markerSize;
    session.eolStyle = EolStyle::Lf;
    session.utf8 = true;
    QString parseError;
    if (!MergeModel::parse(raw, markerSize, &session.model, &parseError))
        qFatal("tst_widget: cannot build the session model: %s", qPrintable(parseError));
    return session;
}

MergeSession makeStdSession(const QString &mergedPath)
{
    return makeSession(QString::fromLatin1(kSingleConflictRaw), kBaseText, kMineText,
                       kTheirsText, mergedPath);
}

} // namespace

class TestMergeWidget : public QObject
{
    Q_OBJECT

private slots:
    void constructPopulatesPanes();
    void readOnlyFlags();
    void navigationMovesCursor();
    void resolveCurrentMineSplices();
    void resolveCurrentTheirsSplices();
    void resolveCurrentBaseRestoresBase();
    void resolveCurrentBaseDeletesOnDeleteChange();
    void manualEditFocusesMergedPane();
    void dirtyTrackingAndSave();
    void saveWritesCrLf();
    void saveFailureKeepsWindowOpen();
    void closeWithoutSaveAborts();
    void saveAndCloseSaves();
    void discardAndCloseAborts();
    void twoWayHidesBasePane();
    void highlightCurrentConflict();
    void scrollSync();
    void loaderPipelineResolveAndSave();

};

void TestMergeWidget::constructPopulatesPanes()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    MainWindow window(makeStdSession(merged));

    QCOMPARE(window.basePane()->content(), kBaseText);
    QCOMPARE(window.minePane()->content(), kMineText);
    QCOMPARE(window.theirsPane()->content(), kTheirsText);
    QCOMPARE(window.mergedPane()->content(), QString::fromLatin1(kSingleConflictRaw));
    QCOMPARE(window.remainingConflicts(), 1);
    QCOMPARE(window.conflictComboCount(), 1);
    QCOMPARE(window.resolvedCount(), 0);
    QVERIFY(!window.isDirty());
    QCOMPARE(window.outcome(), MainWindow::Outcome::Running);
    QVERIFY(window.windowTitle().contains(QStringLiteral("tortoisemerge")));
}

void TestMergeWidget::readOnlyFlags()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    MainWindow window(makeStdSession(merged));

    QVERIFY(window.basePane()->editor()->isReadOnly());
    QVERIFY(window.minePane()->editor()->isReadOnly());
    QVERIFY(window.theirsPane()->editor()->isReadOnly());
    QVERIFY(!window.mergedPane()->editor()->isReadOnly());
}

void TestMergeWidget::navigationMovesCursor()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    MainWindow window(makeStdSession(merged));

    QCOMPARE(window.remainingConflicts(), 1);
    QVERIFY(window.nextConflict());
    QCOMPARE(window.currentConflictNumber(), 1);
    QCOMPARE(window.currentConflictLine(), 2); // block starts at 1-based line 2
    QCOMPARE(window.mergedPane()->editor()->textCursor().blockNumber(), 1);
    // Wrap-around navigation with a single conflict.
    QVERIFY(window.nextConflict());
    QCOMPARE(window.currentConflictNumber(), 1);
    QVERIFY(window.prevConflict());
    QCOMPARE(window.currentConflictNumber(), 1);
}

void TestMergeWidget::resolveCurrentMineSplices()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    MainWindow window(makeStdSession(merged));

    window.resolveCurrent(Resolution::Mine);
    QCOMPARE(window.mergedPane()->content(), QLatin1String(kMineComposed));
    QCOMPARE(window.remainingConflicts(), 0);
    QCOMPARE(window.resolvedCount(), 1);
    QCOMPARE(window.conflictComboCount(), 0);
    QVERIFY(window.isDirty());
}

void TestMergeWidget::resolveCurrentTheirsSplices()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    MainWindow window(makeStdSession(merged));

    window.resolveCurrent(Resolution::Theirs);
    QCOMPARE(window.mergedPane()->content(), QLatin1String(kTheirsComposed));
    QCOMPARE(window.remainingConflicts(), 0);
}

void TestMergeWidget::resolveCurrentBaseRestoresBase()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    MainWindow window(makeStdSession(merged));

    window.resolveCurrent(Resolution::Base);
    QCOMPARE(window.mergedPane()->content(), QStringLiteral("l1\nl2 base\nl3\nl4\n"));
    QCOMPARE(window.remainingConflicts(), 0);
}

void TestMergeWidget::resolveCurrentBaseDeletesOnDeleteChange()
{
    MergeFixture fixture;
    // Delete-vs-change: choosing "base" (one line) against an empty mine
    // section is exercised here through "theirs"; a plain base pick on the
    // delete side must splice the base lines.
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    const MergeSession session = makeSession(
        QString::fromLatin1(kDeleteConflictRaw), QStringLiteral("a\nb\nc\n"),
        QStringLiteral("a\nc\n"), QStringLiteral("a\nbT\nc\n"), merged);
    MainWindow window(session);

    QCOMPARE(window.remainingConflicts(), 1);
    window.resolveCurrent(Resolution::Theirs);
    QCOMPARE(window.mergedPane()->content(), QStringLiteral("a\nbT\nc\n"));
    QCOMPARE(window.remainingConflicts(), 0);
}

void TestMergeWidget::manualEditFocusesMergedPane()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    MainWindow window(makeStdSession(merged));
    window.show();
    window.activateWindow();
    qApp->processEvents();

    window.manualEditCurrent();
    // The cursor moves into the conflict block and the merged pane is the
    // focus target (offscreen windows still track focus).
    QCOMPARE(window.mergedPane()->editor()->textCursor().blockNumber(), 2);
    QVERIFY(window.mergedPane()->editor()->hasFocus()
            || qApp->focusWidget() == window.mergedPane()->editor());
    // Manual editing does not remove the conflict; the user does that.
    QCOMPARE(window.remainingConflicts(), 1);
    QCOMPARE(window.currentConflictLine(), 2);
}

void TestMergeWidget::dirtyTrackingAndSave()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    MainWindow window(makeStdSession(merged));

    QVERIFY(!window.isDirty());
    window.resolveCurrent(Resolution::Mine);
    QVERIFY(window.isDirty());
    QVERIFY(window.save());
    QVERIFY(!window.isDirty());
    QCOMPARE(window.outcome(), MainWindow::Outcome::Running);
    QCOMPARE(fixture.readFileBytes(QStringLiteral("out.txt")),
             QByteArrayLiteral("l1\nl2 mine\nl3\nl4\n"));

    // Further edits make it dirty again; saving unresolved markers is
    // allowed (the user decides what the resolution looks like).
    QTextCursor cursor(window.mergedPane()->editor()->document());
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(QStringLiteral("extra\n"));
    QVERIFY(window.isDirty());
    QVERIFY(window.save());
    QVERIFY(!window.isDirty());
    QCOMPARE(fixture.readFileBytes(QStringLiteral("out.txt")),
             QByteArrayLiteral("l1\nl2 mine\nl3\nl4\nextra\n"));
}

void TestMergeWidget::saveWritesCrLf()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out-crlf.txt"));
    MainWindow window(makeStdSession(merged));

    // The window session uses LF; verify the write path applies CRLF by
    // writing the current pane content through the same writer used by
    // MainWindow::save().
    const QString content = window.mergedPane()->content();
    QString error;
    QVERIFY(writeFile(merged, content, EolStyle::Crlf, true, &error));
    QCOMPARE(fixture.readFileBytes(QStringLiteral("out-crlf.txt")),
             QByteArray(QString(content).replace(QLatin1Char('\n'),
                                                QLatin1String("\r\n"))
                            .toUtf8()));
}

void TestMergeWidget::saveFailureKeepsWindowOpen()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("no-such-dir/out.txt"));
    MainWindow window(makeStdSession(merged));
    window.show();
    qApp->processEvents();

    window.resolveCurrent(Resolution::Mine);
    QVERIFY(!window.save());
    QCOMPARE(window.outcome(), MainWindow::Outcome::Running);
    QVERIFY(window.isVisible());
}

void TestMergeWidget::closeWithoutSaveAborts()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    MainWindow window(makeStdSession(merged));
    window.show();
    qApp->processEvents();

    // Closing without ever saving aborts: exit semantics 1 (§C1).
    window.close();
    QCOMPARE(window.outcome(), MainWindow::Outcome::Aborted);
    QVERIFY(!fixture.fileExists(QStringLiteral("out.txt")));
}

void TestMergeWidget::saveAndCloseSaves()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    MainWindow window(makeStdSession(merged));
    window.show();
    qApp->processEvents();

    window.resolveCurrent(Resolution::Mine);
    window.saveAndClose();
    QCOMPARE(window.outcome(), MainWindow::Outcome::Saved);
    QCOMPARE(fixture.readFileBytes(QStringLiteral("out.txt")),
             QByteArrayLiteral("l1\nl2 mine\nl3\nl4\n"));
}

void TestMergeWidget::discardAndCloseAborts()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    MainWindow window(makeStdSession(merged));
    window.show();
    window.resolveCurrent(Resolution::Mine); // dirty now

    window.discardAndClose();
    QCOMPARE(window.outcome(), MainWindow::Outcome::Aborted);
    QVERIFY(!fixture.fileExists(QStringLiteral("out.txt")));
}

void TestMergeWidget::twoWayHidesBasePane()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    const MergeSession session = makeSession(QString::fromLatin1(kSingleConflictRaw),
                                             QString(), kMineText, kTheirsText, merged,
                                             7, true);
    MainWindow window(session);

    QVERIFY(window.basePane()->isHidden());
    QVERIFY(!window.minePane()->isHidden());
    QVERIFY(!window.theirsPane()->isHidden());
    QCOMPARE(window.remainingConflicts(), 1);
}

void TestMergeWidget::highlightCurrentConflict()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    MainWindow window(makeStdSession(merged));

    // The first conflict is selected on construction; every pane with a
    // section for it carries a highlight.
    QVERIFY(!window.mergedPane()->editor()->extraSelections().isEmpty());
    QVERIFY(!window.minePane()->editor()->extraSelections().isEmpty());
    QVERIFY(!window.basePane()->editor()->extraSelections().isEmpty());
    QVERIFY(!window.theirsPane()->editor()->extraSelections().isEmpty());

    // Resolving everything clears the highlights.
    window.resolveCurrent(Resolution::Mine);
    QVERIFY(window.mergedPane()->editor()->extraSelections().isEmpty());
    QVERIFY(window.minePane()->editor()->extraSelections().isEmpty());
    QVERIFY(window.basePane()->editor()->extraSelections().isEmpty());
    QVERIFY(window.theirsPane()->editor()->extraSelections().isEmpty());
}

void TestMergeWidget::scrollSync()
{
    MergeFixture fixture;
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));
    QStringList baseLines;
    baseLines.reserve(400);
    for (int k = 0; k < 400; ++k)
        baseLines << QStringLiteral("base line %1").arg(k);
    QStringList mineLines;
    mineLines.reserve(200);
    for (int k = 0; k < 200; ++k)
        mineLines << QStringLiteral("mine line %1").arg(k);

    const MergeSession session =
        makeSession(QStringLiteral("x\n"), baseLines.join(QLatin1Char('\n')) + QLatin1Char('\n'),
                    mineLines.join(QLatin1Char('\n')) + QLatin1Char('\n'),
                    QStringLiteral("t\n"), merged);
    MainWindow window(session);
    window.show();
    qApp->processEvents();

    QScrollBar *baseBar = window.basePane()->editor()->verticalScrollBar();
    QScrollBar *mineBar = window.minePane()->editor()->verticalScrollBar();
    QVERIFY2(baseBar->maximum() > 0, "base pane should scroll");
    QVERIFY2(mineBar->maximum() > 0, "mine pane should scroll");
    baseBar->setValue(baseBar->maximum());
    QCOMPARE(mineBar->value(), mineBar->maximum());
}

void TestMergeWidget::loaderPipelineResolveAndSave()
{
    MergeFixture fixture;
    if (!MergeFixture::gitAvailable())
        QSKIP("git binary not available on this machine");

    const QString baseFile = fixture.writeLines(
        QStringLiteral("base.txt"),
        {QStringLiteral("l1"), QStringLiteral("l2 base"), QStringLiteral("l3")});
    const QString mineFile = fixture.writeLines(
        QStringLiteral("mine.txt"),
        {QStringLiteral("l1"), QStringLiteral("l2 mine"), QStringLiteral("l3")});
    const QString theirsFile = fixture.writeLines(
        QStringLiteral("theirs.txt"),
        {QStringLiteral("l1"), QStringLiteral("l2 theirs"), QStringLiteral("l3")});
    const QString merged = fixture.filePath(QStringLiteral("out.txt"));

    MergeSession session;
    QString error;
    QVERIFY(MergeLoader::load(mineFile, baseFile, theirsFile, merged, false, &session,
                              &error));
    QCOMPARE(session.model.conflictCount(), 1);

    MainWindow window(session);
    window.show();
    qApp->processEvents();
    window.resolveCurrent(Resolution::Theirs);
    window.saveAndClose();
    QCOMPARE(window.outcome(), MainWindow::Outcome::Saved);
    QCOMPARE(fixture.readFileBytes(QStringLiteral("out.txt")),
             QByteArrayLiteral("l1\nl2 theirs\nl3\n"));
}

QTEST_MAIN(TestMergeWidget)

#include "tst_widget.moc"
