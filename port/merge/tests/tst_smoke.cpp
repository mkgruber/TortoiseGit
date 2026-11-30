// tst_smoke — runs the REAL tortoisemerge binary as child processes and
// verifies the §C1 CLI contract end to end: the exit-code matrix (save -> 0,
// abort-without-save -> 1, usage -> 2, error/binary -> 1), the additive
// --selftest hook (embedded sample + fixture runs), and that a plain
// interactive launch renders offscreen and stays alive.

#include <QtTest>

#include <QProcess>
#include <QTemporaryDir>

#include "fixture.h"

using ProcResult = MergeFixture::ProcResult;

namespace {

// Standard single-conflict fixture (independent of the implementation):
//   base:   l1 / l2 base / l3 / l4
//   mine:   l1 / l2 mine / l3 / l4
//   theirs: l1 / l2 theirs / l3 / l4
// git merge-file reports 1 conflict; choosing "mine" saves "l1\nl2 mine\nl3\nl4\n".
void writeConflictFixture(MergeFixture *fixture, QString *base, QString *mine,
                          QString *theirs, QString *merged)
{
    *base = fixture->writeLines(
        QStringLiteral("base.txt"),
        {QStringLiteral("l1"), QStringLiteral("l2 base"), QStringLiteral("l3"),
         QStringLiteral("l4")});
    *mine = fixture->writeLines(
        QStringLiteral("mine.txt"),
        {QStringLiteral("l1"), QStringLiteral("l2 mine"), QStringLiteral("l3"),
         QStringLiteral("l4")});
    *theirs = fixture->writeLines(
        QStringLiteral("theirs.txt"),
        {QStringLiteral("l1"), QStringLiteral("l2 theirs"), QStringLiteral("l3"),
         QStringLiteral("l4")});
    *merged = fixture->filePath(QStringLiteral("out.txt"));
}

} // namespace

class TestMergeSmoke : public QObject
{
    Q_OBJECT

private slots:
    void selftestEmbeddedSample();
    void selftestOnFixture();
    void savePathExitsZeroAndWritesResolution();
    void saveCleanMergeExitsZero();
    void abortPathExitsOneWithoutSaving();
    void pickTheirsSavesTheirsContent();
    void markerCollisionEndToEnd();
    void binaryInputRefused();
    void missingInputExitsOne();
    void twoWaySelftestSave();
    void plainLaunchStaysAlive();
    void usageErrorsExitTwo();
    void helpAndVersionExitZero();

};

void TestMergeSmoke::selftestEmbeddedSample()
{
    MergeFixture fixture;
    const ProcResult result = MergeFixture::runBin({QStringLiteral("--selftest")});
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QStringLiteral("merge-selftest: mode=3-way")));
    // The embedded sample contains a marker-looking line, so the loader
    // must have bumped the marker size to 14 — every selftest run proves
    // the collision-free marker-size strategy.
    QVERIFY(result.stdOut.contains(QStringLiteral("marker-size=14")));
    QVERIFY(result.stdOut.contains(QStringLiteral("model-conflicts=2")));
    QVERIFY(result.stdOut.contains(QStringLiteral("eol=lf")));
    QVERIFY(result.stdOut.contains(QStringLiteral("utf8=1")));
    QVERIFY(result.stdOut.contains(QStringLiteral("composed-sha=")));
    QVERIFY(result.stdOut.contains(QStringLiteral("pane-sha=")));
    // Model composition and editor pane agree.
    const QString composed = result.stdOut.section(
        QStringLiteral("composed-sha="), 1).section(QLatin1Char(' '), 0, 0);
    const QString pane = result.stdOut.section(QStringLiteral("pane-sha="), 1)
                             .section(QLatin1Char(' '), 0, 0);
    QCOMPARE(pane, composed);
}

void TestMergeSmoke::selftestOnFixture()
{
    MergeFixture fixture;
    QString base;
    QString mine;
    QString theirs;
    QString merged;
    writeConflictFixture(&fixture, &base, &mine, &theirs, &merged);

    const ProcResult result = MergeFixture::runBin(
        {QStringLiteral("--selftest"), QStringLiteral("--base"), base,
         QStringLiteral("--mine"), mine, QStringLiteral("--theirs"), theirs,
         QStringLiteral("--merged"), merged},
        fixture.dirPath());
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QStringLiteral("marker-size=7")));
    QVERIFY(result.stdOut.contains(QStringLiteral("model-conflicts=1")));
    QVERIFY(result.stdOut.contains(QStringLiteral("mode=3-way")));
    QVERIFY(!fixture.fileExists(QStringLiteral("out.txt"))); // no --save: nothing written
}

void TestMergeSmoke::savePathExitsZeroAndWritesResolution()
{
    MergeFixture fixture;
    QString base;
    QString mine;
    QString theirs;
    QString merged;
    writeConflictFixture(&fixture, &base, &mine, &theirs, &merged);

    const ProcResult result = MergeFixture::runBin(
        {QStringLiteral("--selftest"), QStringLiteral("--base"), base,
         QStringLiteral("--mine"), mine, QStringLiteral("--theirs"), theirs,
         QStringLiteral("--merged"), merged, QStringLiteral("--pick"), QStringLiteral("mine"),
         QStringLiteral("--save")},
        fixture.dirPath());
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QStringLiteral("pane-resolved=1")));
    QVERIFY(result.stdOut.contains(QStringLiteral("pane-remaining=0")));
    QVERIFY(fixture.fileExists(QStringLiteral("out.txt")));
    QCOMPARE(fixture.readFileBytes(QStringLiteral("out.txt")),
             QByteArrayLiteral("l1\nl2 mine\nl3\nl4\n"));
}

void TestMergeSmoke::saveCleanMergeExitsZero()
{
    MergeFixture fixture;
    // No conflicts at all: the tool still opens, and saving the auto-merged
    // result exits 0.
    const QString base = fixture.writeLines(
        QStringLiteral("clean-base.txt"),
        {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")});
    const QString mine = fixture.writeLines(
        QStringLiteral("clean-mine.txt"),
        {QStringLiteral("a1"), QStringLiteral("b"), QStringLiteral("c")});
    const QString theirs = fixture.writeLines(
        QStringLiteral("clean-theirs.txt"),
        {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c3")});
    const QString merged = fixture.filePath(QStringLiteral("clean-out.txt"));

    const ProcResult result = MergeFixture::runBin(
        {QStringLiteral("--selftest"), QStringLiteral("--base"), base,
         QStringLiteral("--mine"), mine, QStringLiteral("--theirs"), theirs,
         QStringLiteral("--merged"), merged, QStringLiteral("--save")},
        fixture.dirPath());
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QStringLiteral("model-conflicts=0")));
    QCOMPARE(fixture.readFileBytes(QStringLiteral("clean-out.txt")),
             QByteArrayLiteral("a1\nb\nc3\n"));
}

void TestMergeSmoke::abortPathExitsOneWithoutSaving()
{
    MergeFixture fixture;
    QString base;
    QString mine;
    QString theirs;
    QString merged;
    writeConflictFixture(&fixture, &base, &mine, &theirs, &merged);

    const ProcResult result = MergeFixture::runBin(
        {QStringLiteral("--selftest"), QStringLiteral("--base"), base,
         QStringLiteral("--mine"), mine, QStringLiteral("--theirs"), theirs,
         QStringLiteral("--merged"), merged, QStringLiteral("--abort")},
        fixture.dirPath());
    QVERIFY(result.started);
    // §C1: user aborted without saving -> exit 1, nothing written.
    QCOMPARE(result.exitCode, 1);
    QVERIFY(result.stdErr.contains(QStringLiteral("aborted, resolution not saved")));
    QVERIFY(!fixture.fileExists(QStringLiteral("out.txt")));
}

void TestMergeSmoke::pickTheirsSavesTheirsContent()
{
    MergeFixture fixture;
    QString base;
    QString mine;
    QString theirs;
    QString merged;
    writeConflictFixture(&fixture, &base, &mine, &theirs, &merged);

    const ProcResult result = MergeFixture::runBin(
        {QStringLiteral("--selftest"), QStringLiteral("--base"), base,
         QStringLiteral("--mine"), mine, QStringLiteral("--theirs"), theirs,
         QStringLiteral("--merged"), merged, QStringLiteral("--pick"),
         QStringLiteral("theirs"), QStringLiteral("--save")},
        fixture.dirPath());
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 0);
    QCOMPARE(fixture.readFileBytes(QStringLiteral("out.txt")),
             QByteArrayLiteral("l1\nl2 theirs\nl3\nl4\n"));
}

void TestMergeSmoke::markerCollisionEndToEnd()
{
    MergeFixture fixture;
    // Content that looks like conflict markers: the tool must bump the
    // marker size, resolve cleanly and save the expected text.
    const QString base = fixture.writeLines(
        QStringLiteral("coll-base.txt"),
        {QStringLiteral("line one"), QStringLiteral("======= fake marker line"),
         QStringLiteral("line three"), QStringLiteral("line four base")});
    const QString mine = fixture.writeLines(
        QStringLiteral("coll-mine.txt"),
        {QStringLiteral("line one"), QStringLiteral("======= fake marker line"),
         QStringLiteral("line three"), QStringLiteral("line four MINE")});
    const QString theirs = fixture.writeLines(
        QStringLiteral("coll-theirs.txt"),
        {QStringLiteral("line one"), QStringLiteral("======= fake marker line"),
         QStringLiteral("line three"), QStringLiteral("line four THEIRS")});
    const QString merged = fixture.filePath(QStringLiteral("coll-out.txt"));

    const ProcResult result = MergeFixture::runBin(
        {QStringLiteral("--selftest"), QStringLiteral("--base"), base,
         QStringLiteral("--mine"), mine, QStringLiteral("--theirs"), theirs,
         QStringLiteral("--merged"), merged, QStringLiteral("--pick"),
         QStringLiteral("theirs"), QStringLiteral("--save")},
        fixture.dirPath());
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QStringLiteral("marker-size=14")));
    QCOMPARE(fixture.readFileBytes(QStringLiteral("coll-out.txt")),
             QByteArrayLiteral("line one\n======= fake marker line\nline three\n"
                               "line four THEIRS\n"));
}

void TestMergeSmoke::binaryInputRefused()
{
    MergeFixture fixture;
    const QString base = fixture.writeLines(QStringLiteral("bin-base.txt"),
                                              {QStringLiteral("a")});
    const QString mine = fixture.writeLines(QStringLiteral("bin-mine.txt"),
                                              {QStringLiteral("a")});
    const QString theirs = fixture.writeFile(QStringLiteral("bin-theirs.txt"),
                                               QByteArray("a\0b\n", 4));
    const QString merged = fixture.filePath(QStringLiteral("bin-out.txt"));

    const ProcResult result = MergeFixture::runBin(
        {QStringLiteral("--selftest"), QStringLiteral("--base"), base,
         QStringLiteral("--mine"), mine, QStringLiteral("--theirs"), theirs,
         QStringLiteral("--merged"), merged},
        fixture.dirPath());
    QVERIFY(result.started);
    // §C1: binary input -> exit 1 with a clear message, no merging.
    QCOMPARE(result.exitCode, 1);
    QVERIFY(result.stdErr.contains(QStringLiteral("binary")));
    QVERIFY(!fixture.fileExists(QStringLiteral("bin-out.txt")));
}

void TestMergeSmoke::missingInputExitsOne()
{
    MergeFixture fixture;
    const QString base = fixture.writeLines(QStringLiteral("base.txt"),
                                              {QStringLiteral("a")});
    const QString theirs = fixture.writeLines(QStringLiteral("theirs.txt"),
                                                {QStringLiteral("a")});
    const ProcResult result = MergeFixture::runBin(
        {QStringLiteral("--selftest"), QStringLiteral("--base"), base,
         QStringLiteral("--mine"), fixture.filePath(QStringLiteral("no-such.txt")),
         QStringLiteral("--theirs"), theirs,
         QStringLiteral("--merged"), fixture.filePath(QStringLiteral("out.txt"))},
        fixture.dirPath());
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 1);
    QVERIFY(!result.stdErr.isEmpty());
}

void TestMergeSmoke::twoWaySelftestSave()
{
    MergeFixture fixture;
    // 2-way mode: two positional files, union semantics. Identical runs
    // merge cleanly; differing ones conflict as one block; picking "theirs"
    // saves the right file.
    const QString left = fixture.writeLines(
        QStringLiteral("left.txt"),
        {QStringLiteral("P1"), QStringLiteral("P2"), QStringLiteral("midA"),
         QStringLiteral("Q1")});
    const QString right = fixture.writeLines(
        QStringLiteral("right.txt"),
        {QStringLiteral("P1"), QStringLiteral("P2"), QStringLiteral("midB"),
         QStringLiteral("Q1")});
    const QString merged = fixture.filePath(QStringLiteral("two-way-out.txt"));

    const ProcResult result = MergeFixture::runBin(
        {QStringLiteral("--selftest"), left, right, QStringLiteral("--merged"), merged,
         QStringLiteral("--pick"), QStringLiteral("theirs"), QStringLiteral("--save")},
        fixture.dirPath());
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QStringLiteral("mode=2-way")));
    QCOMPARE(fixture.readFileBytes(QStringLiteral("two-way-out.txt")),
             QByteArrayLiteral("P1\nP2\nmidB\nQ1\n"));
}

void TestMergeSmoke::plainLaunchStaysAlive()
{
    MergeFixture fixture;
    QString base;
    QString mine;
    QString theirs;
    QString merged;
    writeConflictFixture(&fixture, &base, &mine, &theirs, &merged);

    // A plain interactive launch must render offscreen and keep running
    // (no crash, no premature exit); we kill it after the probe window.
    QProcess process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
    env.insert(QStringLiteral("GIT_CONFIG_GLOBAL"), QStringLiteral("/dev/null"));
    env.insert(QStringLiteral("GIT_CONFIG_SYSTEM"), QStringLiteral("/dev/null"));
    process.setProcessEnvironment(env);
    process.setProgram(QStringLiteral(TORTOISEMERGE_BIN_PATH));
    process.setArguments({QStringLiteral("--base"), base, QStringLiteral("--mine"), mine,
                          QStringLiteral("--theirs"), theirs, QStringLiteral("--merged"),
                          merged});
    process.setWorkingDirectory(fixture.dirPath());
    process.start();
    QVERIFY(process.waitForStarted(10000));
    QVERIFY2(!process.waitForFinished(2500), "the interactive window exited too early");
    QCOMPARE(process.state(), QProcess::Running);
    process.kill();
    QVERIFY(process.waitForFinished(5000));
}

void TestMergeSmoke::usageErrorsExitTwo()
{
    MergeFixture fixture;
    const QList<QStringList> usageCases = {
        QStringList(),                                        // no arguments
        {QStringLiteral("--bogus")},                          // unknown option
        {QStringLiteral("--mine"), QStringLiteral("m.txt")},   // incomplete 3-way
        {QStringLiteral("--base"), QStringLiteral("b"),
         QStringLiteral("--mine"), QStringLiteral("m"), QStringLiteral("--theirs"),
         QStringLiteral("t")}, // missing --merged
        {QStringLiteral("only-one.txt")},                     // 2-way needs two
        {QStringLiteral("a.txt"), QStringLiteral("b.txt"),
         QStringLiteral("c.txt"), QStringLiteral("--merged"),
         QStringLiteral("o.txt")},                            // three positionals
        {QStringLiteral("--pick"), QStringLiteral("mine")},   // --pick without --selftest
        {QStringLiteral("--save")},                           // --save without --selftest
        {QStringLiteral("--abort")},                          // --abort without --selftest
        {QStringLiteral("--selftest"), QStringLiteral("--pick"),
         QStringLiteral("bogus")},                            // invalid --pick value
        {QStringLiteral("--base"), QStringLiteral("b"),
         QStringLiteral("pos.txt"), QStringLiteral("--merged"),
         QStringLiteral("o.txt")},                            // mixed modes
        {QStringLiteral("--base")},                           // missing value
    };
    for (const QStringList &arguments : usageCases) {
        const ProcResult result = MergeFixture::runBin(arguments, fixture.dirPath());
        QVERIFY2(result.started, "process failed to start");
        QVERIFY2(result.exitCode == 2,
                 qPrintable(QStringLiteral("expected exit 2 for '%1', got %2: %3")
                                .arg(arguments.join(QLatin1Char(' ')))
                                .arg(result.exitCode)
                                .arg(result.stdErr)));
        QVERIFY2(!result.stdErr.isEmpty(),
                 qPrintable(arguments.join(QLatin1Char(' '))));
    }
}

void TestMergeSmoke::helpAndVersionExitZero()
{
    MergeFixture fixture;
    const ProcResult help = MergeFixture::runBin({QStringLiteral("--help")});
    QVERIFY(help.started);
    QCOMPARE(help.exitCode, 0);
    QVERIFY(help.stdOut.contains(QStringLiteral("Usage: tortoisemerge")));

    const ProcResult version = MergeFixture::runBin({QStringLiteral("--version")});
    QVERIFY(version.started);
    QCOMPARE(version.exitCode, 0);
    QVERIFY(version.stdOut.startsWith(QStringLiteral("tortoisemerge ")));
}

QTEST_MAIN(TestMergeSmoke)

#include "tst_smoke.moc"
