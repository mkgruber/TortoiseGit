#include <QtTest>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QPen>
#include <QProcess>
#include <QTemporaryDir>

// Smoke tests run the REAL tortoiseidiff binary as a child process, headless
// (QT_QPA_PLATFORM=offscreen is inherited from the ctest environment):
//   * --selftest with no files generates a PNG pair via QImage and loads it
//   * --selftest <left> <right> loads explicit images
//   * --selftest with missing images exits 1
//   * --help/--version/usage errors pin the launcher contract exit codes

#ifndef TORTOISEIDIFF_BIN_PATH
#define TORTOISEIDIFF_BIN_PATH "tortoiseidiff"
#endif

class TestIdiffSmoke : public QObject
{
    Q_OBJECT

private slots:
    void selftestGeneratedPair();
    void selftestExplicitFiles();
    void selftestMissingFilesFail();
    void selftestOneFileIsUsageError();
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

    static ProcResult runBin(const QStringList &arguments);
    static QString makeImage(QTemporaryDir &dir, const QString &name, const QColor &color);
};

TestIdiffSmoke::ProcResult TestIdiffSmoke::runBin(const QStringList &arguments)
{
    QProcess process;
    process.start(QStringLiteral(TORTOISEIDIFF_BIN_PATH), arguments);
    ProcResult result;
    result.started = process.waitForStarted(10000);
    if (!result.started)
        return result;
    process.waitForFinished(30000);
    result.exitCode = (process.exitStatus() == QProcess::NormalExit) ? process.exitCode() : -1;
    result.stdOut = QString::fromUtf8(process.readAllStandardOutput());
    result.stdErr = QString::fromUtf8(process.readAllStandardError());
    return result;
}

QString TestIdiffSmoke::makeImage(QTemporaryDir &dir, const QString &name, const QColor &color)
{
    QImage image(40, 30, QImage::Format_ARGB32);
    image.fill(color);
    QPainter painter(&image);
    painter.setPen(QPen(Qt::white, 2));
    painter.drawLine(0, 0, image.width(), image.height());
    painter.end();
    const QString path = dir.filePath(name);
    image.save(path, "PNG");
    return path;
}

void TestIdiffSmoke::selftestGeneratedPair()
{
    const ProcResult result = runBin({QStringLiteral("--selftest")});
    QVERIFY2(result.started, "tortoiseidiff did not start");
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QStringLiteral("idiff-selftest: left=")));
    QVERIFY(result.stdOut.contains(QStringLiteral("format=png")));
    QVERIFY(result.stdOut.contains(QStringLiteral("size=32x24")));
    QVERIFY(result.stdOut.contains(QStringLiteral("sameSize=true")));
    QVERIFY(result.stdOut.contains(QStringLiteral("overlay=ok blink=ok")));
    QVERIFY(result.stdOut.contains(QStringLiteral("generated=true")));
}

void TestIdiffSmoke::selftestExplicitFiles()
{
    QTemporaryDir dir;
    const QString left = makeImage(dir, QStringLiteral("l.png"), QColor(200, 30, 30));
    const QString right = makeImage(dir, QStringLiteral("r.png"), QColor(30, 30, 200));
    QVERIFY(!left.isEmpty());
    QVERIFY(!right.isEmpty());

    const ProcResult result = runBin(
        {QStringLiteral("--selftest"), left, right});
    QVERIFY2(result.started, "tortoiseidiff did not start");
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QStringLiteral("size=40x30")));
    QVERIFY(result.stdOut.contains(QStringLiteral("sameSize=true")));
    QVERIFY(result.stdOut.contains(QStringLiteral("generated=false")));
}

void TestIdiffSmoke::selftestMissingFilesFail()
{
    QTemporaryDir dir;
    const ProcResult result = runBin(
        {QStringLiteral("--selftest"),
         dir.filePath(QStringLiteral("missing-left.png")),
         dir.filePath(QStringLiteral("missing-right.png"))});
    QVERIFY2(result.started, "tortoiseidiff does not start");
    QCOMPARE(result.exitCode, 1);
    QVERIFY(result.stdOut.contains(QStringLiteral("ERROR")));
}

void TestIdiffSmoke::selftestOneFileIsUsageError()
{
    QTemporaryDir dir;
    const QString left = makeImage(dir, QStringLiteral("l.png"), QColor(1, 2, 3));
    QVERIFY(!left.isEmpty());
    const ProcResult result = runBin({QStringLiteral("--selftest"), left});
    QVERIFY2(result.started, "tortoiseidiff did not start");
    QCOMPARE(result.exitCode, 2);
}

void TestIdiffSmoke::usageErrorsExitTwo()
{
    const ProcResult bogus = runBin({QStringLiteral("--bogus")});
    QVERIFY2(bogus.started, "tortoiseidiff did not start");
    QCOMPARE(bogus.exitCode, 2);

    const ProcResult threeFiles = runBin(
        {QStringLiteral("a.png"), QStringLiteral("b.png"), QStringLiteral("c.png")});
    QVERIFY2(threeFiles.started, "tortoiseidiff did not start");
    QCOMPARE(threeFiles.exitCode, 2);
}

void TestIdiffSmoke::helpAndVersion()
{
    const ProcResult help = runBin({QStringLiteral("--help")});
    QVERIFY2(help.started, "tortoiseidiff did not start");
    QCOMPARE(help.exitCode, 0);
    QVERIFY(help.stdOut.contains(QStringLiteral("Usage: tortoiseidiff")));
    QVERIFY(help.stdOut.contains(QStringLiteral("--selftest")));

    const ProcResult version = runBin({QStringLiteral("--version")});
    QVERIFY2(version.started, "tortoiseidiff did not start");
    QCOMPARE(version.exitCode, 0);
    QVERIFY(version.stdOut.contains(QStringLiteral("tortoiseidiff")));
}

QTEST_MAIN(TestIdiffSmoke)
#include "tst_smoke.moc"
