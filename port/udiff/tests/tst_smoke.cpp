#include <QtTest>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>

// Smoke tests run the REAL tortoiseudiff binary as a child process, headless
// (QT_QPA_PLATFORM=offscreen is inherited from the ctest environment):
//   * --selftest renders the window offscreen and prints a model summary
//   * --selftest - exercises the stdin code path through the real binary
//   * --help/--version/usage errors pin the launcher contract exit codes

#ifndef TORTOISEUDIFF_BIN_PATH
#define TORTOISEUDIFF_BIN_PATH "tortoiseudiff"
#endif

#ifndef TORTOISEUDIFF_SAMPLE_DIFF
#define TORTOISEUDIFF_SAMPLE_DIFF "tests/data/sample.diff"
#endif

class TestUdiffSmoke : public QObject
{
    Q_OBJECT

private slots:
    void selftestOnSampleFile();
    void selftestFromStdin();
    void selftestEmbeddedSample();
    void selftestMissingFileFails();
    void garbageInputReportsIssues();
    void usageErrorsExitTwo();
    void helpAndVersion();

private:
    struct ProcResult
    {
        int exitCode = -1;
        bool started = false;
        QString stdOut;
        QString stdErr;
    };

    static ProcResult runBin(const QStringList &arguments, const QByteArray &stdinData = QByteArray());
    static ProcResult runBinWithStdin(const QStringList &arguments, const QByteArray &stdinData);
    static QString sampleText();
};

QString TestUdiffSmoke::sampleText()
{
    QFile file(QStringLiteral(TORTOISEUDIFF_SAMPLE_DIFF));
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(file.readAll());
}

TestUdiffSmoke::ProcResult TestUdiffSmoke::runBin(const QStringList &arguments, const QByteArray &stdinData)
{
    QProcess process;
    process.start(QStringLiteral(TORTOISEUDIFF_BIN_PATH), arguments);
    ProcResult result;
    result.started = process.waitForStarted(10000);
    if (!result.started)
        return result;
    if (!stdinData.isNull()) {
        process.write(stdinData);
        process.closeWriteChannel();
    }
    process.waitForFinished(30000);
    result.exitCode = (process.exitStatus() == QProcess::NormalExit) ? process.exitCode() : -1;
    result.stdOut = QString::fromUtf8(process.readAllStandardOutput());
    result.stdErr = QString::fromUtf8(process.readAllStandardError());
    return result;
}

TestUdiffSmoke::ProcResult TestUdiffSmoke::runBinWithStdin(const QStringList &arguments,
                                                            const QByteArray &stdinData)
{
    return runBin(arguments, stdinData);
}

void TestUdiffSmoke::selftestOnSampleFile()
{
    const ProcResult result = runBin(
        {QStringLiteral("--selftest"), QStringLiteral(TORTOISEUDIFF_SAMPLE_DIFF)});
    QVERIFY2(result.started, "tortoiseudiff did not start");
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QStringLiteral("udiff-selftest: files=4")));
    QVERIFY(result.stdOut.contains(QStringLiteral("hunks=4")));
    QVERIFY(result.stdOut.contains(QStringLiteral("issues=0")));
    QVERIFY(result.stdOut.contains(QStringLiteral("first=\"src/main.cpp\"")));
    QVERIFY(result.stdOut.contains(QStringLiteral("path=\"src/old_name.cpp => src/renamed.cpp\"")));
    QVERIFY(result.stdOut.contains(QStringLiteral("binary=1")));
    // Rendering the real widget offscreen must not have crashed (exit 0).
}

void TestUdiffSmoke::selftestFromStdin()
{
    const QString sample = sampleText();
    QVERIFY(!sample.isEmpty());
    const ProcResult result = runBinWithStdin(
        {QStringLiteral("--selftest"), QStringLiteral("-")},
        sample.toUtf8());
    QVERIFY2(result.started, "tortoiseudiff did not start");
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QStringLiteral("files=4")));
    QVERIFY(result.stdOut.contains(QStringLiteral("hunks=4")));
}

void TestUdiffSmoke::selftestEmbeddedSample()
{
    const ProcResult result = runBin({QStringLiteral("--selftest")});
    QVERIFY2(result.started, "tortoiseudiff did not start");
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QStringLiteral("files=")));
    QVERIFY(result.stdOut.contains(QStringLiteral("hunks=4")));
}

void TestUdiffSmoke::selftestMissingFileFails()
{
    QTemporaryDir dir;
    const ProcResult result = runBin(
        {QStringLiteral("--selftest"), dir.filePath(QStringLiteral("does-not-exist.diff"))});
    QVERIFY2(result.started, "tortoiseudiff did not start");
    QCOMPARE(result.exitCode, 1);
    QVERIFY(result.stdOut.contains(QStringLiteral("ERROR")));
}

void TestUdiffSmoke::garbageInputReportsIssues()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("garbage.diff"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("this is\nnot a diff\nat all\n");
    file.close();

    const ProcResult result = runBin({QStringLiteral("--selftest"), path});
    QVERIFY2(result.started, "tortoiseudiff did not start");
    QCOMPARE(result.exitCode, 0); // malformed input renders; it is not an error
    QVERIFY(result.stdOut.contains(QStringLiteral("issues=")));
    QVERIFY(!result.stdOut.contains(QStringLiteral("issues=0")));
}

void TestUdiffSmoke::usageErrorsExitTwo()
{
    const ProcResult bogus = runBin({QStringLiteral("--bogus")});
    QVERIFY2(bogus.started, "tortoiseudiff did not start");
    QCOMPARE(bogus.exitCode, 2);

    const ProcResult twoFiles = runBin(
        {QStringLiteral("one.diff"), QStringLiteral("two.diff")});
    QVERIFY2(twoFiles.started, "tortoiseudiff did not start");
    QCOMPARE(twoFiles.exitCode, 2);
}

void TestUdiffSmoke::helpAndVersion()
{
    const ProcResult help = runBin({QStringLiteral("--help")});
    QVERIFY2(help.started, "tortoiseudiff did not start");
    QCOMPARE(help.exitCode, 0);
    QVERIFY(help.stdOut.contains(QStringLiteral("Usage: tortoiseudiff")));
    QVERIFY(help.stdOut.contains(QStringLiteral("--selftest")));

    const ProcResult version = runBin({QStringLiteral("--version")});
    QVERIFY2(version.started, "tortoiseudiff did not start");
    QCOMPARE(version.exitCode, 0);
    QVERIFY(version.stdOut.contains(QStringLiteral("tortoiseudiff")));
}

QTEST_MAIN(TestUdiffSmoke)
#include "tst_smoke.moc"
