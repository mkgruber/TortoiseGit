#include <QtTest>
#include <QDir>
#include <QProcess>
#include <QTemporaryDir>

#include "version.h"

#ifndef TORTOISEGIT_APP_PATH
#define TORTOISEGIT_APP_PATH "tortoisegit" // fallback: hope it is on PATH
#endif

// Smoke test: runs the real tortoisegit binary as a child process and checks
// the command-line contract (help/version output and exit codes).
class tst_Smoke : public QObject
{
    Q_OBJECT

private slots:
    void versionFlag();
    void helpFlag();
    void usageErrorExitsTwo();
    void headlessAboutExitsZero();
    void headlessOutsideWorktreeExitsOne();
    void headlessInsideWorktreeExitsTwo();
    void headlessPhase2CommandInsideWorktreeExitsOne();
    void headlessCloneExitsOne();

private:
    struct ProcResult
    {
        int exitCode = -1;
        bool started = false;
        QString stdOut;
        QString stdErr;
    };

    static ProcResult runApp(const QStringList &arguments);
};

tst_Smoke::ProcResult tst_Smoke::runApp(const QStringList &arguments)
{
    QProcess process;
    process.start(QStringLiteral(TORTOISEGIT_APP_PATH), arguments);
    ProcResult result;
    result.started = process.waitForStarted(10000);
    if (!result.started)
        return result;
    process.waitForFinished(20000);
    result.exitCode = (process.exitStatus() == QProcess::NormalExit) ? process.exitCode() : -1;
    result.stdOut = QString::fromUtf8(process.readAllStandardOutput());
    result.stdErr = QString::fromUtf8(process.readAllStandardError());
    return result;
}

void tst_Smoke::versionFlag()
{
    const ProcResult result = runApp({QStringLiteral("--version")});
    QVERIFY2(result.started, "tortoisegit did not start");
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QStringLiteral("tortoisegit")));
    QVERIFY(result.stdOut.contains(QLatin1String(TORTOISEGIT_VERSION)));
}

void tst_Smoke::helpFlag()
{
    const ProcResult result = runApp({QStringLiteral("--help")});
    QVERIFY2(result.started, "tortoisegit did not start");
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QStringLiteral("--command")));
    QVERIFY(result.stdOut.contains(QStringLiteral("/command:")));
    QVERIFY(result.stdOut.contains(QStringLiteral("--path")));
    QVERIFY(result.stdOut.contains(QStringLiteral("/path:")));

    // the phase-2 command set is documented in the help text
    for (const QString &command : {QStringLiteral("clone"), QStringLiteral("switch"),
                                   QStringLiteral("merge"), QStringLiteral("rebase"),
                                   QStringLiteral("revert"), QStringLiteral("cleanup"),
                                   QStringLiteral("resolve"), QStringLiteral("tag"),
                                   QStringLiteral("stash"), QStringLiteral("rename"),
                                   QStringLiteral("ignore"), QStringLiteral("export")}) {
        QVERIFY2(result.stdOut.contains(command),
                 qPrintable(QStringLiteral("help must mention %1").arg(command)));
    }

    // ... and the v2.1 addition
    QVERIFY(result.stdOut.contains(QStringLiteral("revisiongraph")));

    // short form and TortoiseProc style work as well
    QCOMPARE(runApp({QStringLiteral("-h")}).exitCode, 0);
    QCOMPARE(runApp({QStringLiteral("/help")}).exitCode, 0);
}

void tst_Smoke::usageErrorExitsTwo()
{
    const ProcResult unknownCommand = runApp({QStringLiteral("--command"), QStringLiteral("bogus")});
    QCOMPARE(unknownCommand.exitCode, 2);
    QVERIFY(!unknownCommand.stdErr.isEmpty());

    const ProcResult missingPath = runApp({QStringLiteral("--command"), QStringLiteral("commit")});
    QCOMPARE(missingPath.exitCode, 2);
    QVERIFY(!missingPath.stdErr.isEmpty());

    QCOMPARE(runApp({QStringLiteral("--unknown-option")}).exitCode, 2);
}

void tst_Smoke::headlessAboutExitsZero()
{
    const ProcResult result = runApp({QStringLiteral("--headless"), QStringLiteral("--command"), QStringLiteral("about")});
    QVERIFY2(result.started, "tortoisegit did not start");
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.stdOut.contains(QStringLiteral("tortoisegit")));
    QVERIFY(result.stdOut.contains(QLatin1String(TORTOISEGIT_VERSION)));
}

void tst_Smoke::headlessOutsideWorktreeExitsOne()
{
    const QString noRepo = QDir(QDir::temp()).filePath(QStringLiteral("tgit-smoke-not-a-repo"));
    QDir(noRepo).removeRecursively();

    const ProcResult result = runApp({QStringLiteral("--command"), QStringLiteral("commit"),
                                      QStringLiteral("--path"), noRepo, QStringLiteral("--headless")});
    QVERIFY2(result.started, "tortoisegit did not start");
    QCOMPARE(result.exitCode, 1);
    QVERIFY(result.stdErr.contains(QStringLiteral("not inside a git working tree")));
}

void tst_Smoke::headlessInsideWorktreeExitsTwo()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString repo = temp.filePath(QStringLiteral("repo"));
    QVERIFY(QDir(repo).mkpath(repo));
    QCOMPARE(QProcess::execute(QStringLiteral("git"), {QStringLiteral("-C"), repo, QStringLiteral("init"), QStringLiteral("-q")}), 0);

    const ProcResult result = runApp({QStringLiteral("--command"), QStringLiteral("commit"),
                                      QStringLiteral("--path"), repo, QStringLiteral("--headless")});
    QVERIFY2(result.started, "tortoisegit did not start");
    QCOMPARE(result.exitCode, 2); // display required for dialog commands
    QVERIFY(result.stdErr.contains(QStringLiteral("--headless")));
}

void tst_Smoke::headlessPhase2CommandInsideWorktreeExitsOne()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString repo = temp.filePath(QStringLiteral("repo"));
    QVERIFY(QDir(repo).mkpath(repo));
    QCOMPARE(QProcess::execute(QStringLiteral("git"), {QStringLiteral("-C"), repo, QStringLiteral("init"), QStringLiteral("-q")}), 0);

    // ROADMAP-PHASE2.md section 5.1: phase-2 commands have no headless
    // variant; they fail with exit 1 (phase-1 commands keep exit 2).
    for (const QString &command : {QStringLiteral("switch"), QStringLiteral("merge"),
                                   QStringLiteral("rebase"), QStringLiteral("revert"),
                                   QStringLiteral("cleanup"), QStringLiteral("resolve"),
                                   QStringLiteral("tag"), QStringLiteral("stash"),
                                   QStringLiteral("rename"), QStringLiteral("ignore"),
                                   QStringLiteral("export"), QStringLiteral("revisiongraph")}) {
        const ProcResult result = runApp({QStringLiteral("--command"), command,
                                          QStringLiteral("--path"), repo, QStringLiteral("--headless")});
        QVERIFY2(result.started, qPrintable(QStringLiteral("%1 did not start").arg(command)));
        QVERIFY2(result.exitCode == 1,
                 qPrintable(QStringLiteral("%1 must exit 1 headless, got %2")
                                .arg(command).arg(result.exitCode)));
        QVERIFY2(result.stdErr.contains(QStringLiteral("--headless")),
                 qPrintable(QStringLiteral("%1 must mention --headless").arg(command)));
    }
}

void tst_Smoke::headlessCloneExitsOne()
{
    // clone needs no work tree; headless clone is not implemented either
    const ProcResult result = runApp({QStringLiteral("--command"), QStringLiteral("clone"),
                                      QStringLiteral("--url"), QStringLiteral("https://example.com/x"),
                                      QStringLiteral("--headless")});
    QVERIFY2(result.started, "tortoisegit did not start");
    QCOMPARE(result.exitCode, 1);
    QVERIFY(result.stdErr.contains(QStringLiteral("--headless")));
}

QTEST_GUILESS_MAIN(tst_Smoke)
#include "tst_smoke.moc"
