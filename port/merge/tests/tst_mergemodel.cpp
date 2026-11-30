// tst_mergemodel — headless tests for the diff3 parser (MergeModel), the
// git merge-file runner (MergeRunner) and the loader (MergeLoader).
//
// Pure parser tests run against handcrafted git merge-file output (byte
// exact); pipeline tests run the real `git merge-file` via MergeLoader and
// MergeRunner against temporary fixtures (skipped when git is missing).
// All expected strings are derived independently from the documented diff3
// format and from git's observed behavior, not from the implementation.

#include <QtTest>

#include <QProcess>
#include <QTemporaryDir>

#include "fixture.h"
#include "mergeio.h"
#include "mergeloader.h"
#include "mergemodel.h"
#include "mergerunner.h"

using namespace merge;

namespace {

const char *kSingleConflictRaw =
    "l1\n"
    "<<<<<<< mine-label\n"
    "l2 mine\n"
    "||||||| base-label\n"
    "l2 base\n"
    "=======\n"
    "l2 theirs\n"
    ">>>>>>> theirs-label\n"
    "l3\n"
    "l4\n";

const char *kTwoConflictRaw =
    "a\n"
    "<<<<<<< m\n"
    "bM\n"
    "||||||| b\n"
    "b1\n"
    "=======\n"
    "bT\n"
    ">>>>>>> t\n"
    "c\n"
    "<<<<<<< m\n"
    "dM\n"
    "||||||| b\n"
    "d1\n"
    "=======\n"
    "dT\n"
    ">>>>>>> t\n"
    "e\n";

} // namespace

class TestMergeModel : public QObject
{
    Q_OBJECT

private slots:
    // --- pure helpers ---
    void splitLinesBehavior();
    void markerLineStrictness();
    void findSpanBehavior();

    // --- pure parser ---
    void parseSingleConflict();
    void parseTwoConflicts();
    void parseCleanText();
    void parseReproducesRawByteExact();
    void parseCrlfRaw();
    void parseNoTrailingNewline();
    void parseBlockWithoutBaseSeparator();
    void parseBlockToleratesTrailingCr();
    void parseMalformedUnterminated();
    void parseMalformedMissingSeparator();
    void parseMalformedStraySeparator();
    void parseMalformedStrayEnd();
    void parseMalformedNestedStart();
    void parseInvalidMarkerSize();

    // --- resolution composition ---
    void compositionMine();
    void compositionTheirs();
    void compositionBase();
    void compositionManual();
    void compositionMixed();
    void compositionBookkeeping();

    // --- real git pipeline (MergeRunner + MergeLoader) ---
    void runnerCleanMerge();
    void runnerConflictCountMatchesExitCode();
    void runnerMissingFileFails();
    void runnerMarkerSizeCollision();
    void loaderParsesRealConflict();
    void loaderCrlfRoundTrip();
    void loaderBinaryRefused();
    void loaderMissingInputFails();
    void loaderTwoWayUnion();
    void loaderMarkerLookingContent();

private:
    static bool gitAvailable() { return MergeFixture::gitAvailable(); }
    void writeStdFixture(MergeFixture *fixture, QString *base, QString *mine,
                         QString *theirs, QString *merged);
};

void TestMergeModel::splitLinesBehavior()
{
    bool ends = false;
    QCOMPARE(MergeModel::splitLines(QString(), &ends), QStringList());
    QVERIFY(ends);

    QCOMPARE(MergeModel::splitLines(QStringLiteral("a\nb\n"), &ends),
             (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
    QVERIFY(ends);

    QCOMPARE(MergeModel::splitLines(QStringLiteral("a\nb"), &ends),
             (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
    QVERIFY(!ends);

    QCOMPARE(MergeModel::splitLines(QStringLiteral("a\r\nb\r\n"), &ends),
             (QStringList{QStringLiteral("a\r"), QStringLiteral("b\r")}));
    QVERIFY(ends);

    QCOMPARE(MergeModel::splitLines(QStringLiteral("a\n\nb\n"), &ends),
             (QStringList{QStringLiteral("a"), QString(), QStringLiteral("b")}));
}

void TestMergeModel::markerLineStrictness()
{
    const int n = 7;
    QVERIFY(MergeModel::isMarkerLine(QStringLiteral("<<<<<<< mine"), QLatin1Char('<'), n));
    QVERIFY(MergeModel::isMarkerLine(QStringLiteral("<<<<<<<"), QLatin1Char('<'), n));
    QVERIFY(MergeModel::isMarkerLine(QStringLiteral("<<<<<<<\r"), QLatin1Char('<'), n));
    // More marker characters than the size still starts a marker (label "<").
    QVERIFY(MergeModel::isMarkerLine(QStringLiteral("<<<<<<<< x"), QLatin1Char('<'), n));
    QVERIFY(!MergeModel::isMarkerLine(QStringLiteral("<<<<<< mine"), QLatin1Char('<'), n));
    QVERIFY(!MergeModel::isMarkerLine(QStringLiteral("x <<<<<<<"), QLatin1Char('<'), n));
    QVERIFY(MergeModel::isMarkerLine(QStringLiteral("=======\r"), QLatin1Char('='), n));
    QVERIFY(MergeModel::isMarkerLine(QStringLiteral("||||||| base\r"), QLatin1Char('|'), n));
    QVERIFY(MergeModel::isMarkerLine(QStringLiteral(">>>>>>> t"), QLatin1Char('>'), n));
    // Marker size must match exactly for the *other* characters.
    QVERIFY(!MergeModel::isMarkerLine(QStringLiteral("<<<<<<"), QLatin1Char('<'), n));
}

void TestMergeModel::findSpanBehavior()
{
    const QStringList original = {QStringLiteral("x"), QStringLiteral("a"),
                                  QStringLiteral("b"), QStringLiteral("a"),
                                  QStringLiteral("b"), QStringLiteral("c")};
    const QStringList section = {QStringLiteral("a"), QStringLiteral("b")};
    QCOMPARE(MergeModel::findSpanStart(original, section, 0), 1);
    QCOMPARE(MergeModel::findSpanStart(original, section, 2), 3);
    QCOMPARE(MergeModel::findSpanStart(original, section, 5), -1);
    QCOMPARE(MergeModel::findSpanStart(original, {}, 0), -1);
    QCOMPARE(MergeModel::findSpanStart({}, section, 0), -1);
    // CRLF originals match LF-normalized sections (trailing '\r' tolerated).
    const QStringList crlfOriginal = {QStringLiteral("x\r"), QStringLiteral("a\r"),
                                      QStringLiteral("b\r")};
    QCOMPARE(MergeModel::findSpanStart(crlfOriginal, section, 0), 1);
    // No match.
    QCOMPARE(MergeModel::findSpanStart(original, {QStringLiteral("zz")}, 0), -1);
}

void TestMergeModel::parseSingleConflict()
{
    MergeModel model;
    QString error;
    QVERIFY(MergeModel::parse(QString::fromLatin1(kSingleConflictRaw), 7, &model, &error));
    QCOMPARE(error, QString());
    QCOMPARE(model.markerSize(), 7);
    QCOMPARE(model.eolStyle(), EolStyle::Lf);
    QVERIFY(model.endsWithNewline());
    QCOMPARE(model.conflictCount(), 1);
    QVERIFY(!model.isClean());
    QCOMPARE(model.unresolvedCount(), 1);
    QVERIFY(!model.allResolved());

    const Conflict conflict = model.conflict(0);
    QCOMPARE(conflict.index, 0);
    QCOMPARE(conflict.rawStart, 1);
    QCOMPARE(conflict.mineLabel, QStringLiteral("mine-label"));
    QCOMPARE(conflict.baseLabel, QStringLiteral("base-label"));
    QCOMPARE(conflict.theirsLabel, QStringLiteral("theirs-label"));
    QCOMPARE(conflict.mineLines, (QStringList{QStringLiteral("l2 mine")}));
    QCOMPARE(conflict.baseLines, (QStringList{QStringLiteral("l2 base")}));
    QCOMPARE(conflict.theirsLines, (QStringList{QStringLiteral("l2 theirs")}));
    QCOMPARE(conflict.resolution, Resolution::Unresolved);
    QCOMPARE(conflict.rawBlock.size(), 7);
}

void TestMergeModel::parseTwoConflicts()
{
    MergeModel model;
    QString error;
    QVERIFY(MergeModel::parse(QString::fromLatin1(kTwoConflictRaw), 7, &model, &error));
    QCOMPARE(model.conflictCount(), 2);
    QCOMPARE(model.conflict(0).rawStart, 1);
    QCOMPARE(model.conflict(1).rawStart, 9);
    QCOMPARE(model.conflict(1).mineLines, (QStringList{QStringLiteral("dM")}));
}

void TestMergeModel::parseCleanText()
{
    MergeModel model;
    QString error;
    const QString raw = QStringLiteral("a1\nb\nc3\n");
    QVERIFY(MergeModel::parse(raw, 7, &model, &error));
    QVERIFY(model.isClean());
    QCOMPARE(model.conflictCount(), 0);
    QCOMPARE(model.unresolvedCount(), 0);
    QVERIFY(model.allResolved());
    QCOMPARE(model.mergedText(), raw);
}

void TestMergeModel::parseReproducesRawByteExact()
{
    // While unresolved, mergedText() must reproduce the raw git output
    // byte for byte — for any content, including trailing '\r'.
    for (const char *raw : {kSingleConflictRaw, kTwoConflictRaw}) {
        MergeModel model;
        QString error;
        const QString rawText = QString::fromLatin1(raw);
        QVERIFY(MergeModel::parse(rawText, 7, &model, &error));
        QCOMPARE(model.mergedText(), rawText);
    }
}

void TestMergeModel::parseCrlfRaw()
{
    // git writes markers with the content's line-ending style (verified
    // against git 2.47): every line of this raw output ends with '\r'.
    const QString raw = QStringLiteral("a\r\n<<<<<<< mine\r\nbM\r\n||||||| base\r\n")
        + QStringLiteral("b\r\n=======\r\nbT\r\n>>>>>>> theirs\r\nc\r\n");
    MergeModel model;
    QString error;
    QVERIFY(MergeModel::parse(raw, 7, &model, &error));
    QCOMPARE(model.eolStyle(), EolStyle::Crlf);
    QCOMPARE(model.conflictCount(), 1);
    QCOMPARE(model.conflict(0).mineLines, (QStringList{QStringLiteral("bM\r")}));
    QCOMPARE(model.conflict(0).baseLines, (QStringList{QStringLiteral("b\r")}));
    QCOMPARE(model.conflict(0).theirsLines, (QStringList{QStringLiteral("bT\r")}));
    QCOMPARE(model.mergedText(), raw);
    QCOMPARE(model.normalizedMergedText(),
             QStringLiteral("a\n<<<<<<< mine\nbM\n||||||| base\nb\n=======\nbT\n"
                             ">>>>>>> theirs\nc\n"));
}

void TestMergeModel::parseNoTrailingNewline()
{
    const QString raw = QStringLiteral("a\n<<<<<<< m\nbM\n|||||||\n=======\nbT\n>>>>>>> t");
    MergeModel model;
    QString error;
    QVERIFY(MergeModel::parse(raw, 7, &model, &error));
    QVERIFY(!model.endsWithNewline());
    QCOMPARE(model.mergedText(), raw);
    QCOMPARE(model.conflict(0).baseLines, QStringList());
}

void TestMergeModel::parseBlockWithoutBaseSeparator()
{
    // Plain diff3-less conflict blocks (no ||||||| section) parse too; the
    // base section is then empty. git is always run with --diff3, but the
    // parser stays usable for hand-made or foreign output.
    const QStringList block = {QStringLiteral("<<<<<<< m"), QStringLiteral("mine"),
                               QStringLiteral("======="), QStringLiteral("theirs"),
                               QStringLiteral(">>>>>>> t")};
    QStringList mine;
    QStringList base;
    QStringList theirs;
    QString error;
    QVERIFY(MergeModel::parseBlock(block, 7, &mine, &base, &theirs, &error));
    QCOMPARE(mine, (QStringList{QStringLiteral("mine")}));
    QCOMPARE(base, QStringList());
    QCOMPARE(theirs, (QStringList{QStringLiteral("theirs")}));
}

void TestMergeModel::parseBlockToleratesTrailingCr()
{
    const QStringList block = {QStringLiteral("<<<<<<< m\r"), QStringLiteral("mine\r"),
                               QStringLiteral("||||||| b\r"), QStringLiteral("=======\r"),
                               QStringLiteral("theirs\r"), QStringLiteral(">>>>>>> t\r")};
    QStringList mine;
    QStringList base;
    QStringList theirs;
    QString error;
    QVERIFY(MergeModel::parseBlock(block, 7, &mine, &base, &theirs, &error));
    QCOMPARE(mine, (QStringList{QStringLiteral("mine\r")}));
    QCOMPARE(base, QStringList());
    QCOMPARE(theirs, (QStringList{QStringLiteral("theirs\r")}));
}

void TestMergeModel::parseMalformedUnterminated()
{
    MergeModel model;
    QString error;
    const QString raw = QStringLiteral("a\n<<<<<<< m\nbM\n=======\nbT\n");
    QVERIFY(!MergeModel::parse(raw, 7, &model, &error));
    QVERIFY(error.contains(QStringLiteral("unterminated")));
    QVERIFY(error.contains(QStringLiteral("2"))); // 1-based line number
}

void TestMergeModel::parseMalformedMissingSeparator()
{
    MergeModel model;
    QString error;
    const QString raw = QStringLiteral("<<<<<<< m\nbM\n>>>>>>> t\n");
    QVERIFY(!MergeModel::parse(raw, 7, &model, &error));
    QVERIFY(error.contains(QStringLiteral("=======")));
}

void TestMergeModel::parseMalformedStraySeparator()
{
    MergeModel model;
    QString error;
    const QString raw = QStringLiteral("a\n=======\nb\n");
    QVERIFY(!MergeModel::parse(raw, 7, &model, &error));
    QVERIFY(error.contains(QStringLiteral("unexpected")));
}

void TestMergeModel::parseMalformedStrayEnd()
{
    MergeModel model;
    QString error;
    const QString raw = QStringLiteral("a\n>>>>>>> t\n");
    QVERIFY(!MergeModel::parse(raw, 7, &model, &error));
    QVERIFY(error.contains(QStringLiteral("unexpected")));
}

void TestMergeModel::parseMalformedNestedStart()
{
    // A '<<<<<<<' line INSIDE a conflict block is content: block boundaries
    // come from start/end markers of the exact size (collision-free marker
    // sizes guarantee git's own output never nests). Parsing succeeds and
    // the nested-looking line stays in the mine section.
    MergeModel model;
    QString error;
    const QString raw =
        QStringLiteral("a\n<<<<<<< m\nx\n<<<<<<< m2\ny\n=======\nz\n>>>>>>> t\n");
    QVERIFY(MergeModel::parse(raw, 7, &model, &error));
    QCOMPARE(model.conflictCount(), 1);
    QCOMPARE(model.conflict(0).mineLines,
             (QStringList{QStringLiteral("x"), QStringLiteral("<<<<<<< m2"),
                          QStringLiteral("y")}));
    QCOMPARE(model.conflict(0).theirsLines, (QStringList{QStringLiteral("z")}));
    // A start marker with no end marker at all is an error.
    const QString unterminated = QStringLiteral("a\n<<<<<<< m\nx\n");
    QVERIFY(!MergeModel::parse(unterminated, 7, &model, &error));
    QVERIFY(error.contains(QStringLiteral("unterminated")));
}

void TestMergeModel::parseInvalidMarkerSize()
{
    MergeModel model;
    QString error;
    QVERIFY(!MergeModel::parse(QStringLiteral("a\n"), 0, &model, &error));
    QVERIFY(!MergeModel::parse(QStringLiteral("a\n"), -3, &model, &error));
    QVERIFY(error.contains(QStringLiteral("marker size")));
}

void TestMergeModel::compositionMine()
{
    MergeModel model;
    QString error;
    QVERIFY(MergeModel::parse(QString::fromLatin1(kSingleConflictRaw), 7, &model, &error));
    model.setResolution(0, Resolution::Mine);
    QCOMPARE(model.mergedText(), QStringLiteral("l1\nl2 mine\nl3\nl4\n"));
    QCOMPARE(model.normalizedMergedText(), model.mergedText());
}

void TestMergeModel::compositionTheirs()
{
    MergeModel model;
    QString error;
    QVERIFY(MergeModel::parse(QString::fromLatin1(kSingleConflictRaw), 7, &model, &error));
    model.setResolution(0, Resolution::Theirs);
    QCOMPARE(model.mergedText(), QStringLiteral("l1\nl2 theirs\nl3\nl4\n"));
}

void TestMergeModel::compositionBase()
{
    MergeModel model;
    QString error;
    QVERIFY(MergeModel::parse(QString::fromLatin1(kSingleConflictRaw), 7, &model, &error));
    model.setResolution(0, Resolution::Base);
    QCOMPARE(model.mergedText(), QStringLiteral("l1\nl2 base\nl3\nl4\n"));
}

void TestMergeModel::compositionManual()
{
    MergeModel model;
    QString error;
    QVERIFY(MergeModel::parse(QString::fromLatin1(kSingleConflictRaw), 7, &model, &error));
    model.setManualLines(0, {QStringLiteral("l2 hand")});
    QCOMPARE(model.conflict(0).resolution, Resolution::Manual);
    QCOMPARE(model.mergedText(), QStringLiteral("l1\nl2 hand\nl3\nl4\n"));
    // setResolution resets manual content.
    model.setResolution(0, Resolution::Mine);
    QCOMPARE(model.mergedText(), QStringLiteral("l1\nl2 mine\nl3\nl4\n"));
}

void TestMergeModel::compositionMixed()
{
    MergeModel model;
    QString error;
    QVERIFY(MergeModel::parse(QString::fromLatin1(kTwoConflictRaw), 7, &model, &error));
    model.setResolution(0, Resolution::Mine);
    model.setResolution(1, Resolution::Base);
    QCOMPARE(model.mergedText(), QStringLiteral("a\nbM\nc\nd1\ne\n"));
    model.setResolution(0, Resolution::Theirs);
    model.setResolution(1, Resolution::Theirs);
    QCOMPARE(model.mergedText(), QStringLiteral("a\nbT\nc\ndT\ne\n"));
    QCOMPARE(model.allResolved(), true);
    QCOMPARE(model.unresolvedCount(), 0);
}

void TestMergeModel::compositionBookkeeping()
{
    MergeModel model;
    QString error;
    QVERIFY(MergeModel::parse(QString::fromLatin1(kTwoConflictRaw), 7, &model, &error));
    QCOMPARE(model.unresolvedCount(), 2);
    model.setResolution(1, Resolution::Mine);
    QCOMPARE(model.unresolvedCount(), 1);
    QVERIFY(!model.allResolved());
    model.setResolution(0, Resolution::Theirs);
    QVERIFY(model.allResolved());
    // Out-of-range indices are ignored.
    model.setResolution(7, Resolution::Mine);
    model.setManualLines(-1, {});
    QCOMPARE(model.conflictCount(), 2);
}

void TestMergeModel::runnerCleanMerge()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");
    MergeFixture fixture;
    const QString base = fixture.writeLines(
        QStringLiteral("base.txt"), {QStringLiteral("a"), QStringLiteral("b"),
                                    QStringLiteral("c")});
    const QString mine = fixture.writeLines(
        QStringLiteral("mine.txt"), {QStringLiteral("a1"), QStringLiteral("b"),
                                     QStringLiteral("c")});
    const QString theirs = fixture.writeLines(
        QStringLiteral("theirs.txt"), {QStringLiteral("a"), QStringLiteral("b"),
                                       QStringLiteral("c3")});
    const MergeRunResult result = MergeRunner::run(mine, base, theirs, 7,
        QStringLiteral("mine.txt"), QStringLiteral("base.txt"),
        QStringLiteral("theirs.txt"));
    QVERIFY(result.ok);
    QCOMPARE(result.conflictCount, 0);
    QCOMPARE(QString::fromUtf8(result.rawOutput), QStringLiteral("a1\nb\nc3\n"));
}

void TestMergeModel::runnerConflictCountMatchesExitCode()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");
    MergeFixture fixture;
    const QString base = fixture.writeLines(
        QStringLiteral("base.txt"),
        {QStringLiteral("a"), QStringLiteral("b1"), QStringLiteral("c"),
         QStringLiteral("d1"), QStringLiteral("e")});
    const QString mine = fixture.writeLines(
        QStringLiteral("mine.txt"),
        {QStringLiteral("a"), QStringLiteral("bM"), QStringLiteral("c"),
         QStringLiteral("dM"), QStringLiteral("e")});
    const QString theirs = fixture.writeLines(
        QStringLiteral("theirs.txt"),
        {QStringLiteral("a"), QStringLiteral("bT"), QStringLiteral("c"),
         QStringLiteral("dT"), QStringLiteral("e")});
    const MergeRunResult result = MergeRunner::run(mine, base, theirs, 7,
        QStringLiteral("m"), QStringLiteral("b"), QStringLiteral("t"));
    QVERIFY(result.ok);
    QCOMPARE(result.conflictCount, 2);

    MergeModel model;
    QString error;
    const QString raw = QString::fromUtf8(result.rawOutput);
    QVERIFY(MergeModel::parse(raw, 7, &model, &error));
    QCOMPARE(model.conflictCount(), 2);
    QCOMPARE(model.mergedText(), raw);
    QCOMPARE(model.conflict(0).mineLabel, QStringLiteral("m"));
    QCOMPARE(model.conflict(0).baseLabel, QStringLiteral("b"));
    QCOMPARE(model.conflict(0).theirsLabel, QStringLiteral("t"));
}

void TestMergeModel::runnerMissingFileFails()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");
    MergeFixture fixture;
    const QString base = fixture.writeLines(QStringLiteral("base.txt"),
                                            {QStringLiteral("a")});
    const QString theirs = fixture.writeLines(QStringLiteral("theirs.txt"),
                                              {QStringLiteral("a")});
    const MergeRunResult result = MergeRunner::run(fixture.filePath(QStringLiteral("nope.txt")),
        base, theirs, 7, QStringLiteral("m"), QStringLiteral("b"),
        QStringLiteral("t"));
    QVERIFY(!result.ok);
    QVERIFY(!result.error.isEmpty());
    QVERIFY(result.error.contains(QStringLiteral("failed")));
}

void TestMergeModel::runnerMarkerSizeCollision()
{
    // Input content that looks like a conflict marker must bump the marker
    // size (7 -> 14), and the strict parser then never confuses content
    // with markers.
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    const QStringList mine = {QStringLiteral("line one"),
                               QStringLiteral("======= fake marker line"),
                               QStringLiteral("line three"),
                               QStringLiteral("line four MINE")};
    const QStringList theirs = {QStringLiteral("line one"),
                                QStringLiteral("======= fake marker line"),
                                QStringLiteral("line three"),
                                QStringLiteral("line four THEIRS")};
    const QStringList base = {QStringLiteral("line one"),
                               QStringLiteral("======= fake marker line"),
                               QStringLiteral("line three"),
                               QStringLiteral("line four base")};

    QCOMPARE(MergeRunner::chooseMarkerSize({mine, base, theirs}), 14);
    // The plain 7-size candidate collides; deeper runs of marker characters
    // push the size further.
    const QStringList evil = {QStringLiteral("<<<<<<<<<<<<<< x")};
    QCOMPARE(MergeRunner::chooseMarkerSize({evil, {}, {}}), 28);

    MergeFixture fixture;
    const QString baseFile = fixture.writeLines(QStringLiteral("base.txt"), base);
    const QString mineFile = fixture.writeLines(QStringLiteral("mine.txt"), mine);
    const QString theirsFile = fixture.writeLines(QStringLiteral("theirs.txt"), theirs);

    MergeSession session;
    QString error;
    QVERIFY(MergeLoader::load(mineFile, baseFile, theirsFile,
                              fixture.filePath(QStringLiteral("out.txt")), false, &session,
                              &error));
    QCOMPARE(session.markerSize, 14);
    QCOMPARE(session.model.conflictCount(), 1);
    QVERIFY(session.model.mergedText().contains(QStringLiteral("<<<<<<<<<<<<<< ")));
    // The marker-looking content line survived verbatim as ordinary content.
    QVERIFY(session.model.mergedText().contains(QStringLiteral("======= fake marker line")));
    // Choosing a side yields clean output that still contains the content line.
    MergeModel resolved = session.model;
    resolved.setResolution(0, Resolution::Mine);
    QCOMPARE(resolved.mergedText(),
             QStringLiteral("line one\n======= fake marker line\nline three\n"
                            "line four MINE\n"));
}

void TestMergeModel::loaderParsesRealConflict()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");
    MergeFixture fixture;
    const QString baseFile = fixture.writeLines(
        QStringLiteral("base.txt"),
        {QStringLiteral("l1"), QStringLiteral("l2 base"), QStringLiteral("l3"),
         QStringLiteral("l4")});
    const QString mineFile = fixture.writeLines(
        QStringLiteral("mine.txt"),
        {QStringLiteral("l1"), QStringLiteral("l2 mine"), QStringLiteral("l3"),
         QStringLiteral("l4")});
    const QString theirsFile = fixture.writeLines(
        QStringLiteral("theirs.txt"),
        {QStringLiteral("l1"), QStringLiteral("l2 theirs"), QStringLiteral("l3"),
         QStringLiteral("l4")});
    const QString mergedFile = fixture.filePath(QStringLiteral("out.txt"));

    MergeSession session;
    QString error;
    QVERIFY(MergeLoader::load(mineFile, baseFile, theirsFile, mergedFile, false, &session,
                              &error));
    QCOMPARE(session.twoWay, false);
    QCOMPARE(session.markerSize, 7);
    QCOMPARE(session.gitConflictCount, 1);
    QCOMPARE(session.model.conflictCount(), 1);
    QCOMPARE(session.eolStyle, EolStyle::Lf);
    QCOMPARE(session.utf8, true);
    QCOMPARE(session.mineText, QStringLiteral("l1\nl2 mine\nl3\nl4\n"));
    QCOMPARE(session.baseText, QStringLiteral("l1\nl2 base\nl3\nl4\n"));
    QCOMPARE(session.theirsText, QStringLiteral("l1\nl2 theirs\nl3\nl4\n"));
    QCOMPARE(session.mineLabel, QStringLiteral("mine.txt"));
    QCOMPARE(session.model.conflict(0).mineLines,
              (QStringList{QStringLiteral("l2 mine")}));
}

void TestMergeModel::loaderCrlfRoundTrip()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");
    MergeFixture fixture;
    const QString baseFile = fixture.writeLines(
        QStringLiteral("base.txt"), {QStringLiteral("a"), QStringLiteral("b base"),
                                    QStringLiteral("c")}, true);
    const QString mineFile = fixture.writeLines(
        QStringLiteral("mine.txt"), {QStringLiteral("a"), QStringLiteral("b mine"),
                                    QStringLiteral("c")}, true);
    const QString theirsFile = fixture.writeLines(
        QStringLiteral("theirs.txt"), {QStringLiteral("a"), QStringLiteral("b theirs"),
                                       QStringLiteral("c")}, true);
    const QString mergedFile = fixture.filePath(QStringLiteral("out.txt"));

    MergeSession session;
    QString error;
    QVERIFY(MergeLoader::load(mineFile, baseFile, theirsFile, mergedFile, false, &session,
                              &error));
    QCOMPARE(session.eolStyle, EolStyle::Crlf);
    QCOMPARE(session.model.conflictCount(), 1);

    // Byte-exact reproduction of git's CRLF raw output (markers included).
    const MergeRunResult run = MergeRunner::run(
        mineFile, baseFile, theirsFile, 7, QStringLiteral("mine.txt"),
        QStringLiteral("base.txt"), QStringLiteral("theirs.txt"));
    QVERIFY(run.ok);
    QCOMPARE(session.model.mergedText(), QString::fromUtf8(run.rawOutput));

    // Save path: normalized pane content + CRLF style -> CRLF bytes.
    const QString normalized = session.model.normalizedMergedText();
    QVERIFY(!normalized.contains(QLatin1Char('\r')));
    QString writeError;
    QVERIFY(writeFile(mergedFile, normalized, session.eolStyle, session.utf8,
                      &writeError));
    const QByteArray saved = fixture.readFileBytes(QStringLiteral("out.txt"));
    QVERIFY(saved.contains("\r\n"));
    QVERIFY(!saved.contains('\n') || saved.count("\r\n") == saved.count('\n'));
    // Resolving to theirs and saving yields the exact theirs file bytes.
    MergeModel resolved = session.model;
    resolved.setResolution(0, Resolution::Theirs);
    QVERIFY(writeFile(mergedFile, resolved.normalizedMergedText(), session.eolStyle,
                      session.utf8, &writeError));
    QCOMPARE(fixture.readFileBytes(QStringLiteral("out.txt")),
             fixture.readFileBytes(QStringLiteral("theirs.txt")));
}

void TestMergeModel::loaderBinaryRefused()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");
    MergeFixture fixture;
    const QString baseFile = fixture.writeLines(QStringLiteral("base.txt"),
                                                {QStringLiteral("a")});
    const QString mineFile = fixture.writeLines(QStringLiteral("mine.txt"),
                                                {QStringLiteral("a")});
    QByteArray theirsBytes("a\0binary\0content\n", 17);
    const QString theirsFile = fixture.writeFile(QStringLiteral("theirs.txt"), theirsBytes);

    MergeSession session;
    QString error;
    QVERIFY(!MergeLoader::load(mineFile, baseFile, theirsFile,
                                fixture.filePath(QStringLiteral("out.txt")), false, &session,
                                &error));
    QVERIFY(error.contains(QStringLiteral("binary")));
    QVERIFY(error.contains(QStringLiteral("theirs.txt")));

    // The mine side is also refused.
    const QString mineBinary = fixture.writeFile(QStringLiteral("mine2.txt"),
                                                 QByteArray("x\0y\n", 4));
    QVERIFY(!MergeLoader::load(mineBinary, baseFile, theirsFile,
                               fixture.filePath(QStringLiteral("out.txt")), false, &session,
                               &error));
    QVERIFY(error.contains(QStringLiteral("binary")));
}

void TestMergeModel::loaderMissingInputFails()
{
    MergeFixture fixture;
    const QString baseFile = fixture.writeLines(QStringLiteral("base.txt"),
                                                {QStringLiteral("a")});
    const QString theirsFile = fixture.writeLines(QStringLiteral("theirs.txt"),
                                                  {QStringLiteral("a")});
    MergeSession session;
    QString error;
    QVERIFY(!MergeLoader::load(fixture.filePath(QStringLiteral("missing-mine.txt")), baseFile,
                               theirsFile, fixture.filePath(QStringLiteral("out.txt")),
                               false, &session, &error));
    QVERIFY(error.contains(QStringLiteral("cannot read")));
    QVERIFY(error.contains(QStringLiteral("missing-mine.txt")));
}

void TestMergeModel::loaderTwoWayUnion()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");
    MergeFixture fixture;
    const QString leftFile = fixture.writeLines(
        QStringLiteral("left.txt"),
        {QStringLiteral("P1"), QStringLiteral("P2"), QStringLiteral("midA"),
         QStringLiteral("Q1")});
    const QString rightFile = fixture.writeLines(
        QStringLiteral("right.txt"),
        {QStringLiteral("P1"), QStringLiteral("P2"), QStringLiteral("midB"),
         QStringLiteral("Q1")});
    const QString mergedFile = fixture.filePath(QStringLiteral("out.txt"));

    MergeSession session;
    QString error;
    QVERIFY(MergeLoader::load(leftFile, QString(), rightFile, mergedFile, true, &session,
                              &error));
    QCOMPARE(session.twoWay, true);
    QCOMPARE(session.baseText, QString());
    QCOMPARE(session.baseLines, QStringList());
    QCOMPARE(session.markerSize, 7);
    QCOMPARE(session.model.conflictCount(), 1);
    QCOMPARE(session.model.conflict(0).mineLines,
             (QStringList{QStringLiteral("P1"), QStringLiteral("P2"),
                          QStringLiteral("midA"), QStringLiteral("Q1")}));
    QCOMPARE(session.model.conflict(0).theirsLines,
             (QStringList{QStringLiteral("P1"), QStringLiteral("P2"),
                          QStringLiteral("midB"), QStringLiteral("Q1")}));
    QCOMPARE(session.model.conflict(0).baseLines, QStringList());
    QCOMPARE(session.baseLabel, QStringLiteral("base"));

    MergeModel resolved = session.model;
    resolved.setResolution(0, Resolution::Theirs);
    QCOMPARE(resolved.mergedText(), QStringLiteral("P1\nP2\nmidB\nQ1\n"));
}

void TestMergeModel::loaderMarkerLookingContent()
{
    // Full loader pipeline on files containing marker-like lines at marker
    // size 7 — the loader bumps the size itself, git and the parser agree.
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");
    MergeFixture fixture;
    const QString baseFile = fixture.writeLines(
        QStringLiteral("base.txt"),
        {QStringLiteral("x"), QStringLiteral("<<<<<<< fake"), QStringLiteral("b1"),
         QStringLiteral("y")});
    const QString mineFile = fixture.writeLines(
        QStringLiteral("mine.txt"),
        {QStringLiteral("x"), QStringLiteral("<<<<<<< fake"), QStringLiteral("bM"),
         QStringLiteral("y")});
    const QString theirsFile = fixture.writeLines(
        QStringLiteral("theirs.txt"),
        {QStringLiteral("x"), QStringLiteral("<<<<<<< fake"), QStringLiteral("bT"),
         QStringLiteral("y")});
    MergeSession session;
    QString error;
    QVERIFY(MergeLoader::load(mineFile, baseFile, theirsFile,
                              fixture.filePath(QStringLiteral("out.txt")), false, &session,
                              &error));
    QCOMPARE(session.markerSize, 14);
    QCOMPARE(session.model.conflictCount(), 1);
    QCOMPARE(session.model.mergedText(),
             QString::fromUtf8(MergeRunner::run(
                 mineFile, baseFile, theirsFile, 14, QStringLiteral("mine.txt"),
                 QStringLiteral("base.txt"), QStringLiteral("theirs.txt"))
                 .rawOutput));
}

QTEST_MAIN(TestMergeModel)

#include "tst_mergemodel.moc"
