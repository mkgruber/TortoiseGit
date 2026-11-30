#include <QtTest>

#include <QProcess>
#include <QTemporaryDir>

#include "fixture.h"

// Smoke tests run the REAL tortoiseblame binary as a child process, headless
// (QT_QPA_PLATFORM=offscreen is inherited from the ctest environment):
//   * --selftest renders the window offscreen and prints a model summary
//   * --selftest <file> runs the complete git pipeline on a fixture repo
//   * the §B1 contract exit codes are pinned (0/1/2), including the
//     unmerged-at-HEAD-without---rev rule
//   * a plain (GUI) launch renders offscreen and stays alive (then killed)

#ifndef TORTOISEBLAME_BIN_PATH
#define TORTOISEBLAME_BIN_PATH "tortoiseblame"
#endif

class TestBlameSmoke : public QObject
{
    Q_OBJECT

private slots:
    void selftestEmbeddedSample();
    void selftestOnFixtureRepo();
    void selftestWithRevAndLine();
    void realLaunchRendersAndStaysAlive();
    void unmergedWithoutRevExitsOne();
    void unmergedWithRevExitsZero();
    void nonexistentPathExitsOne();
    void badRevisionExitsOne();
    void usageErrorsExitTwo();
    void helpAndVersionExitZero();
    void selftestMissingFileExitsOne();

private:
    struct ProcResult
    {
        int exitCode = -1;
        bool started = false;
        QString stdOut;
        QString stdErr;
    };
    static ProcResult runBin(const QStringList &arguments,
                             const QString &workDir = QString(),
                             int timeoutMs = 60000);
    static bool gitAvailable();
};

bool TestBlameSmoke::gitAvailable()
{
    QProcess process;
    process.start(QStringLiteral("git"), {QStringLiteral("--version")});
    return process.waitForStarted(5000) && process.waitForFinished(5000)
           && process.exitCode() == 0;
}

TestBlameSmoke::ProcResult TestBlameSmoke::runBin(const QStringList &arguments,
                                                  const QString &workDir,
                                                  int timeoutMs)
{
    QProcess process;
    process.setProgram(QStringLiteral(TORTOISEBLAME_BIN_PATH));
    process.setArguments(arguments);
    if (!workDir.isEmpty())
        process.setWorkingDirectory(workDir);
    process.start();
    ProcResult result;
    result.started = process.waitForStarted(10000);
    if (!result.started)
        return result;
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(5000);
        result.exitCode = -1;
    } else {
        result.exitCode = process.exitCode();
    }
    result.stdOut = QString::fromUtf8(process.readAllStandardOutput());
    result.stdErr = QString::fromUtf8(process.readAllStandardError());
    return result;
}

void TestBlameSmoke::selftestEmbeddedSample()
{
    const ProcResult result = runBin({QStringLiteral("--selftest")});
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QLatin1String("blame-selftest: file=")));
    // The embedded sample: 5 lines, 2 commits, boundary root, no issues.
    QVERIFY(result.stdOut.contains(QLatin1String("lines=5")));
    QVERIFY(result.stdOut.contains(QLatin1String("commits=2")));
    QVERIFY(result.stdOut.contains(QLatin1String("issues=0")));
    QVERIFY(result.stdOut.contains(QLatin1String("author=\"Alice Dev\"")));
    QVERIFY(result.stdOut.contains(QLatin1String("boundary=1")));
    QVERIFY(result.stdOut.contains(QLatin1String("text=\"line five\"")));
    QVERIFY(result.stdErr.isEmpty());
}

void TestBlameSmoke::selftestOnFixtureRepo()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    fixture.writeFile(QStringLiteral("file.txt"),
                     QByteArrayLiteral("alpha\nbeta\ngamma\n"));
    QVERIFY(fixture.add(QStringLiteral("file.txt")));
    QVERIFY(fixture.commitAs(QStringLiteral("Alice Dev"),
                             QStringLiteral("alice@example.com"),
                             QStringLiteral("2024-03-01T10:00:00 +0200"),
                             QStringLiteral("initial: three lines")));
    fixture.writeFile(QStringLiteral("file.txt"),
                      QByteArrayLiteral("alpha\nbeta changed\ngamma\ndelta\nepsilon\n"));
    QVERIFY(fixture.commitAs(QStringLiteral("Bob Builder"),
                             QStringLiteral("bob@example.com"),
                             QStringLiteral("2024-04-02T12:30:00 -0500"),
                             QStringLiteral("append three lines")));

    const ProcResult result = runBin(
        {QStringLiteral("--selftest"), QStringLiteral("file.txt")}, fixture.path());
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QLatin1String("lines=5")));
    QVERIFY(result.stdOut.contains(QLatin1String("rev=HEAD")));
    QVERIFY(result.stdOut.contains(QLatin1String("revisions=2")));
    QVERIFY(result.stdOut.contains(QLatin1String("author=\"Alice Dev\"")));
    QVERIFY(result.stdOut.contains(QLatin1String("author=\"Bob Builder\"")));
    QVERIFY(result.stdOut.contains(QLatin1String("text=\"delta\"")));
    QVERIFY(result.stdErr.isEmpty());
}

void TestBlameSmoke::selftestWithRevAndLine()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    fixture.writeFile(QStringLiteral("file.txt"),
                     QByteArrayLiteral("alpha\nbeta\ngamma\n"));
    QVERIFY(fixture.add(QStringLiteral("file.txt")));
    QVERIFY(fixture.commitAs(QStringLiteral("Alice Dev"),
                             QStringLiteral("alice@example.com"),
                             QStringLiteral("2024-03-01T10:00:00 +0200"),
                             QStringLiteral("initial: three lines")));
    fixture.writeFile(QStringLiteral("file.txt"),
                      QByteArrayLiteral("alpha\nbeta\ngamma\ndelta\n"));
    QVERIFY(fixture.commitAs(QStringLiteral("Bob Builder"),
                             QStringLiteral("bob@example.com"),
                             QStringLiteral("2024-04-02T12:30:00 -0500"),
                             QStringLiteral("append delta")));

    const ProcResult result = runBin(
        {QStringLiteral("--selftest"), QStringLiteral("file.txt"),
         QStringLiteral("--rev"), QStringLiteral("HEAD~1"),
         QStringLiteral("--line"), QStringLiteral("2")},
        fixture.path());
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QLatin1String("rev=HEAD~1")));
    QVERIFY(result.stdOut.contains(QLatin1String("lines=3")));
    QVERIFY(result.stdOut.contains(QLatin1String("target-line=2")));
    QVERIFY(result.stdErr.isEmpty());
}

void TestBlameSmoke::realLaunchRendersAndStaysAlive()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    fixture.writeFile(QStringLiteral("file.txt"), QByteArrayLiteral("one\ntwo\n"));
    QVERIFY(fixture.add(QStringLiteral("file.txt")));
    QVERIFY(fixture.commitAs(QStringLiteral("Alice Dev"),
                             QStringLiteral("alice@example.com"),
                             QStringLiteral("2024-03-01T10:00:00 +0200"),
                             QStringLiteral("initial")));

    // Plain GUI launch (offscreen): the window must come up and the event
    // loop must keep running (no crash); we then kill the process.
    QProcess process;
    process.setProgram(QStringLiteral(TORTOISEBLAME_BIN_PATH));
    process.setArguments({QStringLiteral("file.txt")});
    process.setWorkingDirectory(fixture.path());
    process.start();
    QVERIFY(process.waitForStarted(10000));
    QVERIFY2(process.state() == QProcess::Running || !process.waitForFinished(1500),
             "real launch must not exit on its own");
    QVERIFY2(process.state() == QProcess::Running,
             "real launch crashed or exited early");
    QCOMPARE(process.error(), QProcess::UnknownError);
    process.kill();
    process.waitForFinished(5000);
}

void TestBlameSmoke::unmergedWithoutRevExitsOne()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    fixture.makeConflict(QStringLiteral("story.txt"), QByteArrayLiteral("base\n"),
                        QByteArrayLiteral("ours\n"), QByteArrayLiteral("theirs\n"));

    const ProcResult result = runBin(
        {QStringLiteral("--selftest"), QStringLiteral("story.txt")}, fixture.path());
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 1);
    QVERIFY(result.stdErr.contains(QLatin1String("unmerged"), Qt::CaseInsensitive));
    QVERIFY(result.stdErr.contains(QLatin1String("--rev")));
}

void TestBlameSmoke::unmergedWithRevExitsZero()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    fixture.makeConflict(QStringLiteral("story.txt"), QByteArrayLiteral("base\n"),
                        QByteArrayLiteral("ours\n"), QByteArrayLiteral("theirs\n"));

    const ProcResult result = runBin(
        {QStringLiteral("--selftest"), QStringLiteral("story.txt"),
         QStringLiteral("--rev"), QStringLiteral("HEAD")},
        fixture.path());
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QLatin1String("lines=")));
}

void TestBlameSmoke::nonexistentPathExitsOne()
{
    const ProcResult result =
        runBin({QStringLiteral("--selftest"), QStringLiteral("no-such-file.txt")});
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 1);
    QVERIFY(!result.stdErr.isEmpty());
}

void TestBlameSmoke::selftestMissingFileExitsOne()
{
    // --selftest without --rev on a bogus file: still a git error (exit 1).
    const ProcResult result = runBin(
        {QStringLiteral("--selftest"), QStringLiteral("/definitely/not/a/repo/file.txt")});
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 1);
    QVERIFY(result.stdErr.contains(QLatin1String("not inside a git repository")));
}

void TestBlameSmoke::badRevisionExitsOne()
{
    if (!gitAvailable())
        QSKIP("git binary not available on this machine");

    GitFixture fixture;
    QVERIFY(fixture.isValid());
    fixture.writeFile(QStringLiteral("file.txt"), QByteArrayLiteral("x\n"));
    QVERIFY(fixture.add(QStringLiteral("file.txt")));
    QVERIFY(fixture.commitAs(QStringLiteral("A"), QStringLiteral("a@example.com"),
                             QStringLiteral("2024-01-01T10:00:00 +0000"),
                             QStringLiteral("m")));

    const ProcResult result = runBin(
        {QStringLiteral("--selftest"), QStringLiteral("file.txt"),
         QStringLiteral("--rev"), QStringLiteral("NOSUCHREV")},
        fixture.path());
    QVERIFY(result.started);
    QCOMPARE(result.exitCode, 1);
    QVERIFY(result.stdErr.contains(QLatin1String("NOSUCHREV"), Qt::CaseInsensitive));
}

void TestBlameSmoke::usageErrorsExitTwo()
{
    struct Case
    {
        QStringList arguments;
        const char *name;
    };
    const QList<Case> cases = {
        {{}, "no arguments"},
        {{QStringLiteral("a.txt"), QStringLiteral("b.txt")}, "two files"},
        {{QStringLiteral("--bogus")}, "unknown option"},
        {{QStringLiteral("--line")}, "--line without value"},
        {{QStringLiteral("--line"), QStringLiteral("abc")}, "--line garbage"},
        {{QStringLiteral("--line"), QStringLiteral("0")}, "--line zero"},
        {{QStringLiteral("--line"), QStringLiteral("-3")}, "--line negative"},
        {{QStringLiteral("--rev")}, "--rev without value"},
        {{QStringLiteral("--rev"), QStringLiteral("HEAD"), QStringLiteral("--line"),
         QStringLiteral("2")},
         "--rev without a file"},
    };
    for (const Case &c : cases) {
        const ProcResult result = runBin(c.arguments);
        QVERIFY2(result.started, c.name);
        QVERIFY2(result.exitCode == 2,
                 qPrintable(QStringLiteral("%1: exit code %2").arg(c.name).arg(result.exitCode)));
        QVERIFY2(!result.stdErr.isEmpty(), c.name);
    }
}

void TestBlameSmoke::helpAndVersionExitZero()
{
    const ProcResult help = runBin({QStringLiteral("--help")});
    QVERIFY(help.started);
    QCOMPARE(help.exitCode, 0);
    QVERIFY(help.stdOut.contains(QLatin1String("Usage: tortoiseblame <file> [--rev <rev>] [--line <n>]")));
    QVERIFY(help.stdOut.contains(QLatin1String("--selftest")));

    const ProcResult version = runBin({QStringLiteral("--version")});
    QVERIFY(version.started);
    QCOMPARE(version.exitCode, 0);
    QVERIFY(version.stdOut.contains(QLatin1String("tortoiseblame")));
}

QTEST_MAIN(TestBlameSmoke)
#include "tst_smoke.moc"
