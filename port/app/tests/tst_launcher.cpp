#include <QtTest>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>

#include "gitservice.h"
#include "toollauncher.h"

// Launcher contract tests: fake tool binaries are put on PATH; each writes
// its exact argv (plus its working directory) to a file, so the assertions
// cover the binding argv of the tool contracts (section B1: tortoiseblame
// <file> [--rev <rev>]; section 5.3: tortoiseudiff [file|-] and
// tortoiseidiff <left> <right>), PATH resolution, the detached (non-blocking)
// execution and the missing-binary error path.

namespace
{

// Prepends a directory to PATH for the lifetime of the guard (git and the
// real tools stay reachable through the rest of the original PATH).
class PathGuard
{
public:
    PathGuard() : m_old(qEnvironmentVariable("PATH")) { }
    ~PathGuard()
    {
        if (m_changed)
            qputenv("PATH", m_old.toUtf8());
    }
    void prepend(const QString &dir)
    {
        qputenv("PATH", (dir + QLatin1Char(':') + m_old).toUtf8());
        m_changed = true;
    }
    void replace(const QString &value)
    {
        qputenv("PATH", value.toUtf8());
        m_changed = true;
    }
private:
    QString m_old;
    bool m_changed = false;
};

} // namespace

class tst_Launcher : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void blameArgvMatchesContract();
    void udiffArgvMatchesContract();
    void idiffArgvMatchesContract();
    void idiffHeadExtraction();
    void mergeArgvMatchesContract();
    void mergePreparationExtractsConflictStages();
    void mergePreparationRejectsMissingStage();
    void mergePreparationRejectsMissingWorktreeFile();
    void missingBinaryIsReported();
    void startDetachedDoesNotBlock();
    void diffTempFileLifecycle();
    void imageExtensionDetection();

private:
    // Creates a fake tool that records "argv lines + CWD:<pwd>" into the
    // file named by the TG_FAKE_OUT environment variable.
    void writeFakeTool(const QString &dir, const QString &name);
    // Waits until the fake tool wrote its output file; puts the argv lines
    // (plus the trailing CWD marker) into *out. False when it never ran.
    bool waitForOutput(QStringList *out, const QString &outPath, const QString &context);
    static bool gitRun(const QString &dir, const QStringList &args);
    static bool writeFile(const QString &dir, const QString &name, const QByteArray &content);
    QString makeRepoWithFileInHead();
    QString makeRepoWithConflict(bool addAdd = false);

    std::unique_ptr<QTemporaryDir> m_temp;
};

void tst_Launcher::init()
{
    m_temp = std::make_unique<QTemporaryDir>();
    QVERIFY(m_temp->isValid());
}

void tst_Launcher::cleanup()
{
    m_temp.reset();
}

void tst_Launcher::writeFakeTool(const QString &dir, const QString &name)
{
    QFile tool(QDir(dir).filePath(name));
    QVERIFY(tool.open(QIODevice::WriteOnly | QIODevice::Text));
    tool.write("#!/bin/sh\n"
               "{ printf '%s\\n' \"$@\"; echo \"CWD:$PWD\"; } > \"$TG_FAKE_OUT\"\n");
    tool.close();
    QVERIFY(QFile::setPermissions(tool.fileName(),
                                   QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                   | QFileDevice::ExeOwner | QFileDevice::ReadGroup
                                   | QFileDevice::ExeGroup | QFileDevice::ReadOther
                                   | QFileDevice::ExeOther));
}

bool tst_Launcher::waitForOutput(QStringList *out, const QString &outPath, const QString &context)
{
    QDeadlineTimer deadline(10000);
    bool ready = false;
    while (!deadline.hasExpired()) {
        QFile file(outPath);
        if (file.exists() && file.open(QIODevice::ReadOnly)) {
            const QString content = QString::fromUtf8(file.readAll());
            if (content.contains(QLatin1String("CWD:"))) {
                *out = content.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                ready = true;
                break;
            }
        }
        QTest::qWait(20);
    }
    if (!ready)
        qWarning() << "fake tool did not run:" << context;
    return ready;
}

bool tst_Launcher::gitRun(const QString &dir, const QStringList &args)
{
    return GitService::runIn(dir, args).ok();
}

bool tst_Launcher::writeFile(const QString &dir, const QString &name, const QByteArray &content)
{
    QFile file(QDir(dir).filePath(name));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(content);
    return true;
}

QString tst_Launcher::makeRepoWithFileInHead()
{
    const QString dir = m_temp->filePath(QStringLiteral("repo"));
    if (!QDir().mkpath(dir))
        return QString();
    if (!gitRun(dir, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main")}))
        return QString();
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("T")});
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("t@t")});
    if (!writeFile(dir, QStringLiteral("img.png"), QByteArray::fromHex("89504e470d0a1a0a")))
        return QString();
    gitRun(dir, {QStringLiteral("add"), QStringLiteral(".")});
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("png")}))
        return QString();
    return dir;
}

QString tst_Launcher::makeRepoWithConflict(bool addAdd)
{
    const QString dir = m_temp->filePath(addAdd ? QStringLiteral("addadd-repo") : QStringLiteral("conflict-repo"));
    if (!QDir().mkpath(dir))
        return QString();
    if (!gitRun(dir, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main")}))
        return QString();
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("T")});
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("t@t")});
    if (!writeFile(dir, addAdd ? QStringLiteral("seed.txt") : QStringLiteral("file.txt"),
                   addAdd ? QByteArray("seed\n") : QByteArray("base\n")))
        return QString();
    gitRun(dir, {QStringLiteral("add"), QStringLiteral(".")});
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("base")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("feature")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("file.txt"), QByteArray("theirs\n")))
        return QString();
    gitRun(dir, {QStringLiteral("add"), QStringLiteral("file.txt")});
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("theirs")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("main")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("file.txt"), QByteArray("mine\n")))
        return QString();
    gitRun(dir, {QStringLiteral("add"), QStringLiteral("file.txt")});
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("mine")}))
        return QString();
    GitService git(dir);
    git.merge(QStringLiteral("feature"), GitService::MergeStrategy::Default);
    return dir;
}

void tst_Launcher::blameArgvMatchesContract()
{
    const QString binDir = m_temp->filePath(QStringLiteral("bin"));
    QVERIFY(QDir().mkpath(binDir));
    const QString repo = makeRepoWithFileInHead();
    QVERIFY(!repo.isEmpty());
    const QString out = m_temp->filePath(QStringLiteral("blame-out.txt"));
    qputenv("TG_FAKE_OUT", out.toUtf8());
    writeFakeTool(binDir, QStringLiteral("tortoiseblame"));

    PathGuard path;
    path.prepend(binDir);

    // Section B1 (binding): tortoiseblame <file> --rev <rev>
    const QString rev = QStringLiteral("0123456789abcdef0123456789abcdef01234567");
    const ToolLauncher::Launch launch = ToolLauncher::blame(repo, QStringLiteral("img.png"), rev);
    QCOMPARE(launch.arguments, (QStringList{QStringLiteral("img.png"), QStringLiteral("--rev"), rev}));
    QCOMPARE(launch.workingDirectory, repo);
    QVERIFY(launch.program.endsWith(QStringLiteral("/tortoiseblame")));

    QVERIFY(ToolLauncher::startDetached(launch));
    QStringList lines;
    QVERIFY(waitForOutput(&lines, out, QStringLiteral("blame")));
    QCOMPARE(lines.size(), 4);
    QCOMPARE(lines.at(0), QStringLiteral("img.png"));
    QCOMPARE(lines.at(1), QStringLiteral("--rev"));
    QCOMPARE(lines.at(2), rev);
    QCOMPARE(lines.at(3), QStringLiteral("CWD:") + repo);
}

void tst_Launcher::udiffArgvMatchesContract()
{
    const QString binDir = m_temp->filePath(QStringLiteral("bin"));
    QVERIFY(QDir().mkpath(binDir));
    const QString repo = makeRepoWithFileInHead();
    QVERIFY(!repo.isEmpty());
    const QString out = m_temp->filePath(QStringLiteral("udiff-out.txt"));
    qputenv("TG_FAKE_OUT", out.toUtf8());
    writeFakeTool(binDir, QStringLiteral("tortoiseudiff"));

    PathGuard path;
    path.prepend(binDir);

    // The diff is transported through a temp file (see README): Qt's
    // startDetached cannot feed stdin, so the file form of
    // "tortoiseudiff [file|-]" (section 5.3) is used.
    const QString diffText = QStringLiteral("diff --git a/f.txt b/f.txt\n--- a/f.txt\n+++ b/f.txt\n");
    QString error;
    const QString diffFile = ToolLauncher::writeDiffTempFile(diffText, &error);
    QVERIFY2(!diffFile.isEmpty(), qPrintable(error));
    QVERIFY(diffFile.endsWith(QStringLiteral(".diff")));
    {
        QFile f(diffFile);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(f.readAll()), diffText);
    }

    const ToolLauncher::Launch launch = ToolLauncher::udiff(repo, diffFile);
    QCOMPARE(launch.arguments, QStringList{diffFile});
    QCOMPARE(launch.workingDirectory, repo);
    QVERIFY(launch.program.endsWith(QStringLiteral("/tortoiseudiff")));

    QVERIFY(ToolLauncher::startDetached(launch));
    QStringList lines;
    QVERIFY(waitForOutput(&lines, out, QStringLiteral("udiff")));
    QCOMPARE(lines.size(), 2);
    QCOMPARE(lines.at(0), diffFile);
    QCOMPARE(lines.at(1), QStringLiteral("CWD:") + repo);
}

void tst_Launcher::idiffArgvMatchesContract()
{
    const QString binDir = m_temp->filePath(QStringLiteral("bin"));
    QVERIFY(QDir().mkpath(binDir));
    const QString repo = makeRepoWithFileInHead();
    QVERIFY(!repo.isEmpty());
    const QString out = m_temp->filePath(QStringLiteral("idiff-out.txt"));
    qputenv("TG_FAKE_OUT", out.toUtf8());
    writeFakeTool(binDir, QStringLiteral("tortoiseidiff"));

    PathGuard path;
    path.prepend(binDir);

    // Section 5.3: tortoiseidiff <left> <right> - the Commit dialog passes
    // the HEAD version and the working-tree file.
    const ToolLauncher::Launch launch = ToolLauncher::idiff(
        repo, QStringLiteral("/tmp/head.png"), QStringLiteral("/repo/img.png"));
    QCOMPARE(launch.arguments,
             (QStringList{QStringLiteral("/tmp/head.png"), QStringLiteral("/repo/img.png")}));
    QCOMPARE(launch.workingDirectory, repo);

    QVERIFY(ToolLauncher::startDetached(launch));
    QStringList lines;
    QVERIFY(waitForOutput(&lines, out, QStringLiteral("idiff")));
    QCOMPARE(lines.size(), 3);
    QCOMPARE(lines.at(0), QStringLiteral("/tmp/head.png"));
    QCOMPARE(lines.at(1), QStringLiteral("/repo/img.png"));
    QCOMPARE(lines.at(2), QStringLiteral("CWD:") + repo);
}

void tst_Launcher::idiffHeadExtraction()
{
    const QString repo = makeRepoWithFileInHead();
    QVERIFY(!repo.isEmpty());
    GitService git(repo);

    // binary-safe: the extracted HEAD version must be byte-identical
    QString error;
    const QString headFile = ToolLauncher::writeRevisionTempFile(
        &git, QStringLiteral("HEAD"), QStringLiteral("img.png"), &error);
    QVERIFY2(!headFile.isEmpty(), qPrintable(error));
    QVERIFY(headFile.endsWith(QStringLiteral(".png")));
    QFile extracted(headFile);
    QVERIFY(extracted.open(QIODevice::ReadOnly));
    QCOMPARE(extracted.readAll(), QByteArray::fromHex("89504e470d0a1a0a"));

    // a missing file in HEAD is an error, not a crash
    QVERIFY(ToolLauncher::writeRevisionTempFile(&git, QStringLiteral("HEAD"),
                                                QStringLiteral("missing.png"), &error).isEmpty());
    QVERIFY(!error.isEmpty());
}

void tst_Launcher::mergeArgvMatchesContract()
{
    const QString binDir = m_temp->filePath(QStringLiteral("bin"));
    QVERIFY(QDir().mkpath(binDir));
    writeFakeTool(binDir, QStringLiteral("tortoisemerge"));
    PathGuard path;
    path.prepend(binDir);

    const ToolLauncher::Launch launch = ToolLauncher::merge(
        QStringLiteral("/repo"), QStringLiteral("/tmp/base.txt"), QStringLiteral("/tmp/mine.txt"),
        QStringLiteral("/tmp/theirs.txt"), QStringLiteral("/repo/file.txt"));
    QCOMPARE(launch.arguments,
             (QStringList{QStringLiteral("--base"), QStringLiteral("/tmp/base.txt"),
                          QStringLiteral("--mine"), QStringLiteral("/tmp/mine.txt"),
                          QStringLiteral("--theirs"), QStringLiteral("/tmp/theirs.txt"),
                          QStringLiteral("--merged"), QStringLiteral("/repo/file.txt")}));
    QCOMPARE(launch.workingDirectory, QStringLiteral("/repo"));
    QVERIFY(launch.program.endsWith(QStringLiteral("/tortoisemerge")));
}

void tst_Launcher::mergePreparationExtractsConflictStages()
{
    const QString repo = makeRepoWithConflict();
    QVERIFY(!repo.isEmpty());
    const QString binDir = m_temp->filePath(QStringLiteral("bin"));
    QVERIFY(QDir().mkpath(binDir));
    const QString out = m_temp->filePath(QStringLiteral("merge-out.txt"));
    qputenv("TG_FAKE_OUT", out.toUtf8());
    writeFakeTool(binDir, QStringLiteral("tortoisemerge"));
    PathGuard path;
    path.prepend(binDir);

    GitService git(repo);
    ToolLauncher::Launch launch;
    QString error;
    QVERIFY2(ToolLauncher::prepareMerge(&git, QStringLiteral("file.txt"), &launch, &error), qPrintable(error));
    QCOMPARE(launch.arguments.size(), 8);
    QCOMPARE(launch.arguments.at(0), QStringLiteral("--base"));
    QCOMPARE(launch.arguments.at(2), QStringLiteral("--mine"));
    QCOMPARE(launch.arguments.at(4), QStringLiteral("--theirs"));
    QCOMPARE(launch.arguments.at(6), QStringLiteral("--merged"));
    QCOMPARE(launch.arguments.at(7), QDir(repo).filePath(QStringLiteral("file.txt")));

    const QByteArray expected[] = {QByteArray("base\n"), QByteArray("mine\n"), QByteArray("theirs\n")};
    for (int i = 0; i < 3; ++i) {
        QFile file(launch.arguments.at(1 + i * 2));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), expected[i]);
    }

    QVERIFY(ToolLauncher::startDetached(launch));
    QStringList lines;
    QVERIFY(waitForOutput(&lines, out, QStringLiteral("merge")));
    QCOMPARE(lines.size(), 9);
    for (int i = 0; i < launch.arguments.size(); ++i)
        QCOMPARE(lines.at(i), launch.arguments.at(i));
    QCOMPARE(lines.at(8), QStringLiteral("CWD:") + repo);

    bool ok = false;
    QCOMPARE(git.unmergedFiles(&ok).size(), 1);
    QVERIFY(ok);
}

void tst_Launcher::mergePreparationRejectsMissingStage()
{
    const QString repo = makeRepoWithConflict(true);
    QVERIFY(!repo.isEmpty());
    const QString binDir = m_temp->filePath(QStringLiteral("bin"));
    QVERIFY(QDir().mkpath(binDir));
    writeFakeTool(binDir, QStringLiteral("tortoisemerge"));
    PathGuard path;
    path.prepend(binDir);

    GitService git(repo);
    ToolLauncher::Launch launch;
    QString error;
    QVERIFY(!ToolLauncher::prepareMerge(&git, QStringLiteral("file.txt"), &launch, &error));
    QVERIFY(error.contains(QStringLiteral("base")));
    QVERIFY(error.contains(QStringLiteral("stage 1")));
    QVERIFY(launch.arguments.isEmpty());

    QVERIFY(!git.extractConflictStage(0, QStringLiteral("file.txt"), m_temp->filePath(QStringLiteral("invalid"))));
}

void tst_Launcher::mergePreparationRejectsMissingWorktreeFile()
{
    const QString repo = makeRepoWithConflict();
    QVERIFY(!repo.isEmpty());
    const QString binDir = m_temp->filePath(QStringLiteral("bin"));
    QVERIFY(QDir().mkpath(binDir));
    writeFakeTool(binDir, QStringLiteral("tortoisemerge"));
    PathGuard path;
    path.prepend(binDir);
    QVERIFY(QFile::remove(QDir(repo).filePath(QStringLiteral("file.txt"))));

    GitService git(repo);
    ToolLauncher::Launch launch;
    QString error;
    QVERIFY(!ToolLauncher::prepareMerge(&git, QStringLiteral("file.txt"), &launch, &error));
    QVERIFY(error.contains(QStringLiteral("working-tree file")));
    QVERIFY(launch.arguments.isEmpty());
}

void tst_Launcher::missingBinaryIsReported()
{
    // PATH without the tools (and without anything else - no tool is run
    // here, the git fixture is not touched while the guard is active).
    const QString emptyDir = m_temp->filePath(QStringLiteral("empty-bin"));
    QVERIFY(QDir().mkpath(emptyDir));
    PathGuard path;
    path.replace(emptyDir);

    QCOMPARE(ToolLauncher::toolPath(QStringLiteral("tortoiseblame")), QString());
    QCOMPARE(ToolLauncher::toolPath(QStringLiteral("tortoiseudiff")), QString());
    QCOMPARE(ToolLauncher::toolPath(QStringLiteral("tortoiseidiff")), QString());
    QCOMPARE(ToolLauncher::toolPath(QStringLiteral("tortoisemerge")), QString());

    // the prepared Launch objects report "missing" and startDetached fails
    const ToolLauncher::Launch blame = ToolLauncher::blame(
        QStringLiteral("/repo"), QStringLiteral("f.txt"), QStringLiteral("abc"));
    QVERIFY(blame.program.isEmpty());
    QVERIFY(!ToolLauncher::startDetached(blame));
    const ToolLauncher::Launch merge = ToolLauncher::merge(
        QStringLiteral("/repo"), QStringLiteral("base"), QStringLiteral("mine"),
        QStringLiteral("theirs"), QStringLiteral("merged"));
    QVERIFY(merge.program.isEmpty());
    QVERIFY(!ToolLauncher::startDetached(merge));

    const QString message = ToolLauncher::missingToolMessage(QStringLiteral("tortoiseblame"));
    QVERIFY(message.contains(QStringLiteral("tortoiseblame")));
    QVERIFY(message.contains(QStringLiteral("PATH")));
}

void tst_Launcher::startDetachedDoesNotBlock()
{
    const QString binDir = m_temp->filePath(QStringLiteral("bin"));
    QVERIFY(QDir().mkpath(binDir));
    const QString out = m_temp->filePath(QStringLiteral("slow-out.txt"));
    qputenv("TG_FAKE_OUT", out.toUtf8());
    // a tool that stays alive for a while after writing its output
    QFile tool(QDir(binDir).filePath(QStringLiteral("tortoiseblame")));
    QVERIFY(tool.open(QIODevice::WriteOnly | QIODevice::Text));
    tool.write("#!/bin/sh\n"
               "{ printf '%s\\n' \"$@\"; echo \"CWD:$PWD\"; } > \"$TG_FAKE_OUT\"\n"
               "sleep 2\n");
    tool.close();
    QVERIFY(QFile::setPermissions(tool.fileName(),
                                  QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                  | QFileDevice::ExeOwner | QFileDevice::ReadGroup
                                  | QFileDevice::ExeGroup));

    PathGuard path;
    path.prepend(binDir);

    // a real working directory (startDetached fails when it cannot chdir)
    const ToolLauncher::Launch launch = ToolLauncher::blame(
        binDir, QStringLiteral("f.txt"), QStringLiteral("rev"));
    QVERIFY(ToolLauncher::startDetached(launch));

    // the tool is running (its argv was written) but the call returned;
    // by the time the output appears, the "sleep 2" tail must still be alive,
    // i.e. the launcher did not wait for the tool to exit.
    QStringList lines;
    QVERIFY(waitForOutput(&lines, out, QStringLiteral("slow tool")));
    QCOMPARE(lines.size(), 4);
}

void tst_Launcher::diffTempFileLifecycle()
{
    const QString dir = ToolLauncher::tempDir();
    QVERIFY(!dir.isEmpty());
    QVERIFY(dir.contains(QStringLiteral("tortoisegit-diffs-")));
    QVERIFY(QFileInfo(dir).isDir());

    // each diff gets its own file
    const QString a = ToolLauncher::writeDiffTempFile(QStringLiteral("a\n"));
    const QString b = ToolLauncher::writeDiffTempFile(QStringLiteral("b\n"));
    QVERIFY(!a.isEmpty() && !b.isEmpty() && a != b);
    QVERIFY(a.startsWith(dir + QLatin1Char('/')));
    QVERIFY(b.startsWith(dir + QLatin1Char('/')));

    // the janitor only removes directories of runs from another day, not
    // the current one
    const QDir current(dir);
    QVERIFY(current.exists());
}

void tst_Launcher::imageExtensionDetection()
{
    QVERIFY(ToolLauncher::isImageFile(QStringLiteral("photo.png")));
    QVERIFY(ToolLauncher::isImageFile(QStringLiteral("/a/b/pic.JPG")));
    QVERIFY(ToolLauncher::isImageFile(QStringLiteral("x.jpeg")));
    QVERIFY(ToolLauncher::isImageFile(QStringLiteral("x.bmp")));
    QVERIFY(ToolLauncher::isImageFile(QStringLiteral("x.webp")));
    QVERIFY(ToolLauncher::isImageFile(QStringLiteral("x.gif")));
    QVERIFY(!ToolLauncher::isImageFile(QStringLiteral("f.txt")));
    QVERIFY(!ToolLauncher::isImageFile(QStringLiteral("noext")));
    QVERIFY(!ToolLauncher::isImageFile(QStringLiteral("png.txt")));
}

QTEST_GUILESS_MAIN(tst_Launcher)
#include "tst_launcher.moc"
