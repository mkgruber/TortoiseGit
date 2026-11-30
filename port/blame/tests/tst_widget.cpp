#include <QtTest>

#include <QClipboard>
#include <QSignalSpy>

#include "authorcolors.h"
#include "blamemodel.h"
#include "blameview.h"
#include "mainwindow.h"
#include "sampleporcelain.h"

// Widget construction tests — everything runs offscreen (QT_QPA_PLATFORM is
// forced by ctest): build the window, load the embedded porcelain sample,
// exercise target-line highlight, search, the info panel and copy.

class TestBlameWidget : public QObject
{
    Q_OBJECT

private slots:
    void constructsWindowWithLoadedModel();
    void authorColorsAreStable();
    void targetLineHighlightAndScroll();
    void targetLineClamping();
    void searchFindsAndWraps();
    void searchNoMatch();
    void infoPanelShowsCommit();
    void infoPanelShowsBoundaryAndFake();
    void copyPutsSelectedRowsIntoClipboard();
    void emptyModelWindow();
    void issuesSurfaceInStatusBar();

private:
    static blame::BlameModel sampleModel();
};

blame::BlameModel TestBlameWidget::sampleModel()
{
    return blame::BlameModel::parse(QByteArray(blame::kSamplePorcelain));
}

void TestBlameWidget::constructsWindowWithLoadedModel()
{
    MainWindow window;
    window.loadBlameModel(sampleModel(), QStringLiteral("file.txt"));
    window.show();

    QCOMPARE(window.windowTitle(),
             QStringLiteral("tortoiseblame — file.txt @ HEAD"));
    QCOMPARE(window.blameView()->blameModel()->lineCount(), 5);
    QCOMPARE(window.blameView()->tableModel()->rowCount(), 5);
    QCOMPARE(window.blameView()->tableModel()->columnCount(), 5);

    // Header labels.
    QCOMPARE(window.blameView()->tableModel()->headerData(0, Qt::Horizontal).toString(),
             QStringLiteral("Line"));
    QCOMPARE(window.blameView()->tableModel()->headerData(4, Qt::Horizontal).toString(),
             QStringLiteral("Text"));

    // Model data accessors.
    QCOMPARE(window.blameView()->tableModel()->lineNumberAt(2), 3);
    QCOMPARE(window.blameView()->tableModel()->lineAt(2).text,
             QStringLiteral("new line three"));
    QCOMPARE(window.blameView()->tableModel()->shortShaAt(2),
             QStringLiteral("cc0d1e2f"));
    QCOMPARE(window.blameView()->tableModel()->dateAt(0),
             QStringLiteral("2024-03-01 10:00"));
    QCOMPARE(window.blameView()->rowForLineNumber(4), 3);
    QCOMPARE(window.blameView()->rowForLineNumber(99), -1);

    QVERIFY(window.statusSummary().contains(QLatin1String("file.txt")));
    QVERIFY(window.statusSummary().contains(QLatin1String("5 lines")));
    QVERIFY(window.statusSummary().contains(QLatin1String("2 distinct commits")));
}

void TestBlameWidget::authorColorsAreStable()
{
    // Same author → same color, always (stable FNV-1a hash, not qHash).
    const QColor a1 = blame::AuthorColors::textColor(QStringLiteral("Alice Dev"));
    const QColor a2 = blame::AuthorColors::textColor(QStringLiteral("Alice Dev"));
    const QColor b = blame::AuthorColors::textColor(QStringLiteral("Bob Builder"));
    QCOMPARE(a1, a2);
    QVERIFY(a1 != b);
    // Readable on white backgrounds.
    QVERIFY(a1.lightness() <= 160);
    QVERIFY(a1.lightness() > 40);

    // Different authors map to a spread of hues.
    QColor previous;
    for (const QString &name : {QStringLiteral("Aa"), QStringLiteral("Bb"),
                                QStringLiteral("Cc"), QStringLiteral("Dd")}) {
        const QColor c = blame::AuthorColors::textColor(name);
        QVERIFY(c != previous);
        previous = c;
    }
}

void TestBlameWidget::targetLineHighlightAndScroll()
{
    MainWindow window;
    window.loadBlameModel(sampleModel(), QStringLiteral("file.txt"));
    window.show();

    window.setTargetLine(3);
    QCOMPARE(window.targetLine(), 3);
    QCOMPARE(window.blameView()->targetLine(), 3);
    QCOMPARE(window.currentLineNumber(), 3);
    QVERIFY(window.blameView()->isMatch(3) == false); // match tint is separate

    // Line 1 highlights and scrolls to the top row.
    window.setTargetLine(1);
    QCOMPARE(window.currentLineNumber(), 1);
}

void TestBlameWidget::targetLineClamping()
{
    MainWindow window;
    window.loadBlameModel(sampleModel(), QStringLiteral("file.txt"));
    window.show();

    // Beyond the last line: clamped to the last line.
    QCOMPARE(window.setTargetLine(99), 5);
    QCOMPARE(window.currentLineNumber(), 5);
    QCOMPARE(window.targetLine(), 5);
}

void TestBlameWidget::searchFindsAndWraps()
{
    MainWindow window;
    window.loadBlameModel(sampleModel(), QStringLiteral("file.txt"));
    window.show();
    window.setTargetLine(1);

    QVERIFY(window.findNext(QStringLiteral("beta"), false));
    QCOMPARE(window.matchCount(), 1);
    QCOMPARE(window.currentLineNumber(), 2);

    // Case-insensitive by default.
    QVERIFY(window.findNext(QStringLiteral("ALPHA"), false));
    QCOMPARE(window.currentLineNumber(), 1);

    // Case-sensitive narrows the result set.
    QVERIFY(window.findNext(QStringLiteral("ALPHA"), true) == false);
    QCOMPARE(window.matchCount(), 0);

    // "line" occurs in the summaries too — search covers text, author, sha
    // and summary; wrap around across all matches.
    QVERIFY(window.findNext(QStringLiteral("line"), false));
    const int first = window.currentLineNumber();
    QVERIFY(first >= 2);
    const int total = window.matchCount();
    QVERIFY(total >= 3);
    for (int k = 0; k < total; ++k)
        QVERIFY(window.findNext(QStringLiteral("line"), false));
    QCOMPARE(window.currentLineNumber(), first);

    // Backwards search.
    QVERIFY(window.findPrev(QStringLiteral("line"), false));
    QVERIFY(window.currentLineNumber() != first);
}

void TestBlameWidget::searchNoMatch()
{
    MainWindow window;
    window.loadBlameModel(sampleModel(), QStringLiteral("file.txt"));
    window.show();

    QVERIFY(!window.findNext(QStringLiteral("does-not-exist"), false));
    QCOMPARE(window.matchCount(), 0);
}

void TestBlameWidget::infoPanelShowsCommit()
{
    MainWindow window;
    window.loadBlameModel(sampleModel(), QStringLiteral("file.txt"));
    window.show();

    window.blameView()->setCurrentLineNumber(3); // Bob's line
    const QString info = window.infoPanelText();
    QVERIFY(info.contains(QStringLiteral("Bob Builder")));
    QVERIFY(info.contains(QStringLiteral("bob@example.com")));
    QVERIFY(info.contains(QStringLiteral("append three lines")));
    QVERIFY(info.contains(QStringLiteral("cc0d1e2f3a4b5c6d7e8f9a0b1c2d3e4f5a6b7c8d")));
    QVERIFY(info.contains(QStringLiteral("file.txt")));
}

void TestBlameWidget::infoPanelShowsBoundaryAndFake()
{
    MainWindow window;
    window.loadBlameModel(sampleModel(), QStringLiteral("file.txt"));
    window.show();

    window.blameView()->setCurrentLineNumber(1); // Alice, boundary commit
    QVERIFY(window.infoPanelText().contains(QStringLiteral("boundary"), Qt::CaseInsensitive));

    // Fake ancestor (all-zero sha) line.
    const QByteArray porcelain =
        "1111111111111111111111111111111111111111 1 1 1\n"
        "author Committed Dev\n"
        "author-mail <dev@example.com>\n"
        "author-time 1709280000\n"
        "author-tz +0000\n"
        "committer Committed Dev\n"
        "committer-mail <dev@example.com>\n"
        "committer-time 1709280000\n"
        "committer-tz +0000\n"
        "summary committed\n"
        "filename file.txt\n"
        "\tcommitted line\n"
        "0000000000000000000000000000000000000000 2 2 1\n"
        "author Not Committed Yet\n"
        "author-mail <not.committed.yet>\n"
        "author-time 1709280000\n"
        "author-tz +0000\n"
        "committer Not Committed Yet\n"
        "committer-mail <not.committed.yet>\n"
        "committer-time 1709280000\n"
        "committer-tz +0000\n"
        "summary Version of file.txt from file.txt\n"
        "filename file.txt\n"
        "\tuncommitted line\n";
    const blame::BlameModel model = blame::BlameModel::parse(porcelain);
    window.loadBlameModel(model, QStringLiteral("file.txt"));
    window.show();
    window.blameView()->setCurrentLineNumber(2);
    QVERIFY(window.infoPanelText().contains(QStringLiteral("Not in any commit")));
}

void TestBlameWidget::copyPutsSelectedRowsIntoClipboard()
{
    MainWindow window;
    window.loadBlameModel(sampleModel(), QStringLiteral("file.txt"));
    window.show();

    window.blameView()->setCurrentLineNumber(2);
    window.blameView()->selectAll();
    const QString copied = window.blameView()->copySelection();
    QVERIFY(copied.contains(QLatin1String("alpha")));
    QVERIFY(copied.contains(QLatin1Char('\t'))); // column separator

    // Ctrl+C through the key handler puts it on the clipboard.
    QApplication::clipboard()->setText(QString());
    QTest::keyClick(window.blameView(), Qt::Key_C, Qt::ControlModifier);
    QVERIFY(QApplication::clipboard()->text().contains(QLatin1String("alpha")));
}

void TestBlameWidget::emptyModelWindow()
{
    MainWindow window;
    const blame::BlameModel empty = blame::BlameModel::parse(QByteArray());
    window.loadBlameModel(empty, QStringLiteral("empty.txt"));
    window.show();

    QCOMPARE(window.blameView()->tableModel()->rowCount(), 0);
    QCOMPARE(window.currentLineNumber(), 0);
    QCOMPARE(window.setTargetLine(1), 0); // no lines: no target
    QVERIFY(!window.findNext(QStringLiteral("x"), false));
}

void TestBlameWidget::issuesSurfaceInStatusBar()
{
    MainWindow window;
    const blame::BlameModel garbage =
        blame::BlameModel::parse(QByteArrayLiteral("not porcelain at all\n"));
    window.loadBlameModel(garbage, QStringLiteral("bad.txt"));
    window.show();

    QVERIFY(window.statusSummary().contains(QLatin1String("0 lines")));
    QVERIFY(window.infoPanelText().isEmpty());
}

QTEST_MAIN(TestBlameWidget)
#include "tst_widget.moc"
