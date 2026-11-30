#include <QtTest>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "gitservice.h"

class tst_GitService : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void isWorktree();
    void statusParsing();
    void renameStatusParsing();
    void logParsing();
    void logSkipAndBody();
    void logEmptyRepository();
    void commitRoundTrip();
    void amendRoundTrip();
    void stageUnstage();
    void unstageOnUnbornHead();
    void configOperations();
    void changedFiles();
    void lastCommitMessage();
    void runFailure();
    void currentBranchAndHead();
    void remotesList();
    void createAndSwitchBranch();

private:
    // Fixture helpers return an empty QString on failure (QVERIFY is not
    // usable in non-void functions); requireRepo() turns that into a failure.
    QString makeRepo(const QString &name = QStringLiteral("repo"));   // fresh repo with user config
    QString makeRepoWithCommit();             // ... plus one commit with one file
    void requireRepo(const QString &dir);
    static bool gitRun(const QString &dir, const QStringList &args);
    static bool writeFile(const QString &dir, const QString &name, const QString &content);

    std::unique_ptr<QTemporaryDir> m_temp;
};

void tst_GitService::init()
{
    m_temp = std::make_unique<QTemporaryDir>();
    QVERIFY(m_temp->isValid());
}

void tst_GitService::cleanup()
{
    m_temp.reset();
}

bool tst_GitService::gitRun(const QString &dir, const QStringList &args)
{
    return GitService::runIn(dir, args).ok();
}

bool tst_GitService::writeFile(const QString &dir, const QString &name, const QString &content)
{
    QFile file(QDir(dir).filePath(name));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    file.write(content.toUtf8());
    return true;
}

QString tst_GitService::makeRepo(const QString &name)
{
    const QString dir = m_temp->filePath(name);
    if (!QDir().mkpath(dir))
        return QString();
    if (!gitRun(dir, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("Test User")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("test@example.com")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("config"), QStringLiteral("commit.gpgsign"), QStringLiteral("false")}))
        return QString();
    return dir;
}

QString tst_GitService::makeRepoWithCommit()
{
    const QString dir = makeRepo();
    if (dir.isEmpty())
        return QString();
    if (!writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\n")))
        return QString();
    if (!gitRun(dir, {QStringLiteral("add"), QStringLiteral("file.txt")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("Initial commit")}))
        return QString();
    return dir;
}

void tst_GitService::requireRepo(const QString &dir)
{
    QVERIFY2(!dir.isEmpty(), "fixture repository could not be created");
}

void tst_GitService::isWorktree()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);
    QString toplevel;
    QVERIFY(git.isWorktree(&toplevel));
    QCOMPARE(toplevel, QDir(dir).absolutePath());

    const QString plainDir = m_temp->filePath(QStringLiteral("plain"));
    QVERIFY(QDir().mkpath(plainDir));
    GitService notARepo(plainDir);
    QVERIFY(!notARepo.isWorktree());
    QVERIFY(!notARepo.isWorktree(nullptr));

    GitService missing(QStringLiteral("/no/such/dir/for/tgit/tests"));
    QVERIFY(!missing.isWorktree());
}

void tst_GitService::statusParsing()
{
    const QString dir = makeRepo();
    requireRepo(dir);
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("content\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("add"), QStringLiteral("file.txt")}));
    QVERIFY(writeFile(dir, QStringLiteral("new.txt"), QStringLiteral("untracked\n")));

    GitService git(dir);
    bool ok = false;
    QString error;
    const QList<GitService::StatusEntry> entries = git.status(&ok, &error);
    QVERIFY(ok);
    QVERIFY(error.isEmpty());
    QCOMPARE(entries.size(), 2);

    const GitService::StatusEntry stagedEntry = entries.at(0);
    QCOMPARE(stagedEntry.path, QStringLiteral("file.txt"));
    QCOMPARE(stagedEntry.x, QChar(u'A'));
    QVERIFY(stagedEntry.staged());
    QVERIFY(!stagedEntry.hasWorktreeChanges());
    QCOMPARE(stagedEntry.statusText(), QStringLiteral("Added"));

    const GitService::StatusEntry untrackedEntry = entries.at(1);
    QCOMPARE(untrackedEntry.path, QStringLiteral("new.txt"));
    QCOMPARE(untrackedEntry.xyString(), QStringLiteral("??"));
    QVERIFY(untrackedEntry.untracked());
    QVERIFY(!untrackedEntry.staged());
    QCOMPARE(untrackedEntry.statusText(), QStringLiteral("Untracked"));
}

void tst_GitService::renameStatusParsing()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    QVERIFY(gitRun(dir, {QStringLiteral("mv"), QStringLiteral("file.txt"), QStringLiteral("renamed.txt")}));

    GitService git(dir);
    bool ok = false;
    const QList<GitService::StatusEntry> entries = git.status(&ok);
    QVERIFY(ok);
    QCOMPARE(entries.size(), 1);
    const GitService::StatusEntry entry = entries.at(0);
    QCOMPARE(entry.path, QStringLiteral("renamed.txt"));
    QCOMPARE(entry.oldPath, QStringLiteral("file.txt"));
    QCOMPARE(entry.statusText(), QStringLiteral("Renamed"));
    QVERIFY(entry.staged());
}

void tst_GitService::logParsing()
{
    const QString dir = makeRepo();
    requireRepo(dir);
    QVERIFY(writeFile(dir, QStringLiteral("a.txt"), QStringLiteral("a\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("add"), QStringLiteral("a.txt")}));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("First commit")}));
    QVERIFY(writeFile(dir, QStringLiteral("a.txt"), QStringLiteral("a\nb\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"),
                         QStringLiteral("Second subject\n\nBody line 1\nBody line 2")}));
    QVERIFY(writeFile(dir, QStringLiteral("a.txt"), QStringLiteral("a\nb\nc\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Third commit")}));

    GitService git(dir);
    bool ok = false;
    QString error;
    const QList<GitService::LogEntry> entries = git.log(500, 0, &ok, &error);
    QVERIFY(ok);
    QVERIFY(error.isEmpty());
    QCOMPARE(entries.size(), 3);

    // newest first
    QCOMPARE(entries.at(0).subject, QStringLiteral("Third commit"));
    QCOMPARE(entries.at(1).subject, QStringLiteral("Second subject"));
    QCOMPARE(entries.at(2).subject, QStringLiteral("First commit"));

    const GitService::LogEntry &head = entries.at(0);
    QCOMPARE(head.sha.size(), 40);
    QCOMPARE(head.author, QStringLiteral("Test User"));
    QVERIFY(head.date.contains(QStringLiteral("202")));
    QVERIFY(head.refs.contains(QStringLiteral("main")));
    QVERIFY(head.refs.contains(QStringLiteral("HEAD")));

    const GitService::LogEntry &second = entries.at(1);
    QVERIFY(second.body.contains(QStringLiteral("Body line 1")));
    QVERIFY(second.body.contains(QStringLiteral("Body line 2")));
}

void tst_GitService::logSkipAndBody()
{
    const QString dir = makeRepo();
    requireRepo(dir);
    for (int i = 1; i <= 5; ++i) {
        QVERIFY(writeFile(dir, QStringLiteral("f%1.txt").arg(i), QStringLiteral("v%1\n").arg(i)));
        QVERIFY(gitRun(dir, {QStringLiteral("add"), QStringLiteral("f%1.txt").arg(i)}));
        QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("commit %1").arg(i)}));
    }

    GitService git(dir);
    bool ok = false;
    const QList<GitService::LogEntry> page = git.log(2, 1, &ok);
    QVERIFY(ok);
    QCOMPARE(page.size(), 2);
    QCOMPARE(page.at(0).subject, QStringLiteral("commit 4"));
    QCOMPARE(page.at(1).subject, QStringLiteral("commit 3"));

    // a skip beyond the end is empty, but not an error
    const QList<GitService::LogEntry> beyond = git.log(10, 100, &ok);
    QVERIFY(ok);
    QVERIFY(beyond.isEmpty());
}

void tst_GitService::logEmptyRepository()
{
    const QString dir = makeRepo(); // no commits yet
    requireRepo(dir);
    GitService git(dir);
    bool ok = false;
    QString error;
    const QList<GitService::LogEntry> entries = git.log(500, 0, &ok, &error);
    QVERIFY(ok); // no commits yet is not an error
    QVERIFY(error.isEmpty());
    QVERIFY(entries.isEmpty());
}

void tst_GitService::commitRoundTrip()
{
    const QString dir = makeRepo();
    requireRepo(dir);
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("content\n")));

    GitService git(dir);
    QVERIFY(git.stage(QStringLiteral("file.txt")).ok());

    bool ok = false;
    const QList<GitService::StatusEntry> staged = git.status(&ok);
    QVERIFY(ok);
    QCOMPARE(staged.size(), 1);
    QVERIFY(staged.at(0).staged());

    QString newSha;
    const GitService::Result r = git.commit(QStringLiteral("Initial commit"), false, &newSha);
    QVERIFY2(r.ok(), qPrintable(r.combinedError()));
    QCOMPARE(newSha.size(), 40);

    const QList<GitService::StatusEntry> clean = git.status(&ok);
    QVERIFY(ok);
    QVERIFY(clean.isEmpty());

    const QList<GitService::LogEntry> log = git.log(10);
    QCOMPARE(log.size(), 1);
    QCOMPARE(log.at(0).subject, QStringLiteral("Initial commit"));
    QCOMPARE(log.at(0).sha, newSha);
}

void tst_GitService::amendRoundTrip()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\nchanged\n")));

    GitService git(dir);
    QVERIFY(git.stage(QStringLiteral("file.txt")).ok());
    QString sha;
    const GitService::Result r = git.commit(QStringLiteral("Amended message"), true, &sha);
    QVERIFY2(r.ok(), qPrintable(r.combinedError()));

    bool ok = false;
    const QList<GitService::LogEntry> log = git.log(10, 0, &ok);
    QVERIFY(ok);
    QCOMPARE(log.size(), 1); // amended, not added
    QCOMPARE(log.at(0).subject, QStringLiteral("Amended message"));
    QCOMPARE(log.at(0).sha, sha);
}

void tst_GitService::stageUnstage()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\nmodified\n")));

    GitService git(dir);
    QVERIFY(git.stage(QStringLiteral("file.txt")).ok());
    bool ok = false;
    QList<GitService::StatusEntry> entries = git.status(&ok);
    QVERIFY(ok);
    QCOMPARE(entries.at(0).x, QChar(u'M'));
    QVERIFY(entries.at(0).staged());

    QVERIFY(git.unstage(QStringLiteral("file.txt")).ok());
    entries = git.status(&ok);
    QVERIFY(ok);
    QCOMPARE(entries.at(0).x, QChar(u' '));
    QCOMPARE(entries.at(0).y, QChar(u'M'));
    QVERIFY(!entries.at(0).staged());
}

void tst_GitService::unstageOnUnbornHead()
{
    const QString dir = makeRepo(); // no commits
    requireRepo(dir);
    QVERIFY(writeFile(dir, QStringLiteral("new.txt"), QStringLiteral("content\n")));

    GitService git(dir);
    QVERIFY(git.headSha().isEmpty());
    QVERIFY(git.stage(QStringLiteral("new.txt")).ok());
    bool ok = false;
    QList<GitService::StatusEntry> entries = git.status(&ok);
    QVERIFY(ok);
    QCOMPARE(entries.at(0).x, QChar(u'A'));

    // `git reset HEAD` cannot work before the first commit; unstage must
    // still succeed.
    const GitService::Result r = git.unstage(QStringLiteral("new.txt"));
    QVERIFY2(r.ok(), qPrintable(r.combinedError()));
    entries = git.status(&ok);
    QVERIFY(ok);
    QCOMPARE(entries.at(0).xyString(), QStringLiteral("??"));
}

void tst_GitService::configOperations()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);

    bool found = false;
    QCOMPARE(git.configGet(QStringLiteral("user.name"), &found), QStringLiteral("Test User"));
    QVERIFY(found);

    QVERIFY(git.configGet(QStringLiteral("tgit.missing.key"), &found).isEmpty());
    QVERIFY(!found);

    QVERIFY(git.configSet(QStringLiteral("user.email"), QStringLiteral("updated@example.com")).ok());
    QCOMPARE(git.configGet(QStringLiteral("user.email")), QStringLiteral("updated@example.com"));

    bool ok = false;
    const QList<GitService::ConfigEntry> entries = git.configList(&ok);
    QVERIFY(ok);
    QVERIFY(entries.size() >= 4);
    bool sawEmail = false;
    for (const GitService::ConfigEntry &entry : entries) {
        if (entry.key == QStringLiteral("user.email")) {
            sawEmail = true;
            QCOMPARE(entry.value, QStringLiteral("updated@example.com"));
        }
    }
    QVERIFY(sawEmail);

    QVERIFY(git.configUnset(QStringLiteral("user.email")).ok());
    QVERIFY(git.configGet(QStringLiteral("user.email"), &found).isEmpty());
    QVERIFY(!found);

    // unsetting a key that is not set is fine too
    QVERIFY(git.configUnset(QStringLiteral("tgit.never.set")).ok());
}

void tst_GitService::changedFiles()
{
    const QString dir = makeRepo();
    requireRepo(dir);
    QVERIFY(writeFile(dir, QStringLiteral("f1.txt"), QStringLiteral("1\n")));
    QVERIFY(writeFile(dir, QStringLiteral("f2.txt"), QStringLiteral("2\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("add"), QStringLiteral("f1.txt")}));
    QVERIFY(gitRun(dir, {QStringLiteral("add"), QStringLiteral("f2.txt")}));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("Add two files")}));

    GitService git(dir);
    const QString sha = git.headSha();
    QVERIFY(!sha.isEmpty());

    bool ok = false;
    QList<GitService::FileChange> changes = git.changedFiles(sha, &ok);
    QVERIFY(ok);
    QCOMPARE(changes.size(), 2);
    QCOMPARE(changes.at(0).status, QStringLiteral("A"));
    QCOMPARE(changes.at(0).statusText(), QStringLiteral("Added"));
    QCOMPARE(changes.at(1).path, QStringLiteral("f2.txt"));

    QVERIFY(gitRun(dir, {QStringLiteral("mv"), QStringLiteral("f1.txt"), QStringLiteral("f1renamed.txt")}));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Rename f1")}));
    const QString renameSha = git.headSha();

    changes = git.changedFiles(renameSha, &ok);
    QVERIFY(ok);
    QCOMPARE(changes.size(), 1);
    QCOMPARE(changes.at(0).status.left(1), QStringLiteral("R"));
    QCOMPARE(changes.at(0).path, QStringLiteral("f1renamed.txt"));
    QCOMPARE(changes.at(0).oldPath, QStringLiteral("f1.txt"));
    QCOMPARE(changes.at(0).statusText(), QStringLiteral("Renamed"));
}

void tst_GitService::lastCommitMessage()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);
    const QString message = git.lastCommitMessage().trimmed();
    QVERIFY(message.contains(QStringLiteral("Initial commit")));
}

void tst_GitService::runFailure()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    // a missing object is a hard error (note: `rev-parse --verify <full-hex>`
    // only checks the format, so use cat-file to probe the database)
    const GitService::Result r = GitService::runIn(dir, {QStringLiteral("cat-file"), QStringLiteral("-t"),
                                                        QStringLiteral("deadbeef")});
    QVERIFY(!r.ok());
    QVERIFY(r.exitCode != 0);
    QVERIFY(!r.combinedError().isEmpty());

    // unknown subcommand
    const GitService::Result bogus = GitService::runIn(dir, {QStringLiteral("definitely-not-a-command")});
    QVERIFY(!bogus.ok());

    // missing working directory
    const GitService::Result missing = GitService::runIn(QStringLiteral("/no/such/dir"), {QStringLiteral("status")});
    QVERIFY(!missing.ok());
    QVERIFY(missing.combinedError().contains(QStringLiteral("does not exist")));
}

void tst_GitService::currentBranchAndHead()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);
    QCOMPARE(git.currentBranch(), QStringLiteral("main"));
    QCOMPARE(git.headSha().size(), 40);

    // On a fresh repository symbolic-ref still reports the unborn branch
    // name; the sha helper reports "no HEAD" as empty.
    const QString fresh = makeRepo(QStringLiteral("fresh"));
    requireRepo(fresh);
    GitService gitFresh(fresh);
    QCOMPARE(gitFresh.currentBranch(), QStringLiteral("main"));
    QVERIFY(gitFresh.headSha().isEmpty());
}

void tst_GitService::remotesList()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    QVERIFY(gitRun(dir, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"),
                         m_temp->filePath(QStringLiteral("remote.git"))}));

    GitService git(dir);
    bool ok = false;
    const QStringList remotes = git.remotes(&ok);
    QVERIFY(ok);
    QCOMPARE(remotes, QStringList{QStringLiteral("origin")});
}

void tst_GitService::createAndSwitchBranch()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);
    const QString sha = git.headSha();

    const GitService::Result branch = git.createBranch(QStringLiteral("feature"), sha);
    QVERIFY2(branch.ok(), qPrintable(branch.combinedError()));
    QVERIFY(GitService::runIn(dir, {QStringLiteral("rev-parse"), QStringLiteral("--verify"),
                                   QStringLiteral("refs/heads/feature")}).ok());

    const GitService::Result sw = git.switchToRevision(sha);
    QVERIFY2(sw.ok(), qPrintable(sw.combinedError()));
    QCOMPARE(git.currentBranch(), QStringLiteral("HEAD")); // detached
}

QTEST_GUILESS_MAIN(tst_GitService)
#include "tst_gitservice.moc"
