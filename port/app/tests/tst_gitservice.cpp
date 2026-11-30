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

    // phase 2
    void cloneArgsBuilding();
    void mergeArgsBuilding();
    void cloneFromBareFixture();
    void refsListing();
    void dirtyState();
    void switchAndTrackingBranch();
    void mergeFastForward();
    void mergeConflictAndAbort();
    void rebaseConflictAndAbort();
    void revertSelectedPaths();
    void cleanupDryRunAndClean();
    void tagOperations();
    void stashOperations();
    void stashKeepIndex();
    void renameOperation();
    void ignoreOperations();
    void patternMatching();
    void exportOperations();
    void mergetoolOperation();

private:
    // Fixture helpers return an empty QString on failure (QVERIFY is not
    // usable in non-void functions); requireRepo() turns that into a failure.
    QString makeRepo(const QString &name = QStringLiteral("repo"));   // fresh repo with user config
    QString makeRepoWithCommit();             // ... plus one commit with one file
    QString makeBareFixture();               // bare clone with main + feature branches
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


QString tst_GitService::makeBareFixture()
{
    // A local bare "origin" with a main and a feature branch (TESTENV: tests
    // stay hermetic, clone/fetch fixtures are local bare repos).
    const QString source = makeRepoWithCommit();
    if (source.isEmpty())
        return QString();
    if (!gitRun(source, {QStringLiteral("branch"), QStringLiteral("feature")}))
        return QString();
    const QString bare = m_temp->filePath(QStringLiteral("origin.git"));
    if (!gitRun(source, {QStringLiteral("clone"), QStringLiteral("--bare"), source, bare}))
        return QString();
    return bare;
}

// ---- phase 2 -----------------------------------------------------------------

void tst_GitService::cloneArgsBuilding()
{
    const QStringList plain = {QStringLiteral("clone"), QStringLiteral("--progress"),
                               QStringLiteral("u"), QStringLiteral("t")};
    const QStringList recursive = {QStringLiteral("clone"), QStringLiteral("--progress"),
                                   QStringLiteral("--recursive"), QStringLiteral("u"), QStringLiteral("t")};
    const QStringList noTarget = {QStringLiteral("clone"), QStringLiteral("--progress"), QStringLiteral("u")};
    QCOMPARE(GitService::cloneArgs(QStringLiteral("u"), QStringLiteral("t"), false), plain);
    QCOMPARE(GitService::cloneArgs(QStringLiteral("u"), QStringLiteral("t"), true), recursive);
    // an empty target lets git derive the directory name from the URL
    QCOMPARE(GitService::cloneArgs(QStringLiteral("u"), QString(), false), noTarget);
}

void tst_GitService::mergeArgsBuilding()
{
    using S = GitService::MergeStrategy;
    const QStringList plain = {QStringLiteral("merge"), QStringLiteral("f")};
    const QStringList ffOnly = {QStringLiteral("merge"), QStringLiteral("--ff-only"), QStringLiteral("f")};
    const QStringList noFF = {QStringLiteral("merge"), QStringLiteral("--no-ff"), QStringLiteral("f")};
    const QStringList squash = {QStringLiteral("merge"), QStringLiteral("--squash"), QStringLiteral("f")};
    QCOMPARE(GitService::mergeArgs(QStringLiteral("f"), S::Default), plain);
    QCOMPARE(GitService::mergeArgs(QStringLiteral("f"), S::FastForwardOnly), ffOnly);
    QCOMPARE(GitService::mergeArgs(QStringLiteral("f"), S::NoFastForward), noFF);
    QCOMPARE(GitService::mergeArgs(QStringLiteral("f"), S::Squash), squash);
}

void tst_GitService::cloneFromBareFixture()
{
    const QString bare = makeBareFixture();
    requireRepo(bare);

    const QString parent = m_temp->filePath(QStringLiteral("clones"));
    QVERIFY(QDir().mkpath(parent));
    GitService git(parent);
    const QString target = parent + QStringLiteral("/repo");

    const GitService::Result r = git.clone(bare, target, false);
    QVERIFY2(r.ok(), qPrintable(r.combinedError()));
    QVERIFY(QFileInfo::exists(target + QStringLiteral("/file.txt")));

    GitService cloned(target);
    QString toplevel;
    QVERIFY(cloned.isWorktree(&toplevel));
    QCOMPARE(cloned.currentBranch(), QStringLiteral("main"));
    QVERIFY(!cloned.headSha().isEmpty());

    // an empty URL fails without spawning a broken git command
    const GitService::Result noUrl = git.clone(QString(), target, false);
    QVERIFY(!noUrl.ok());
    QVERIFY(noUrl.combinedError().contains(QStringLiteral("no clone URL")));
}

void tst_GitService::refsListing()
{
    const QString bare = makeBareFixture();
    requireRepo(bare);
    const QString parent = m_temp->filePath(QStringLiteral("clones"));
    QVERIFY(QDir().mkpath(parent));
    GitService git(parent);
    QVERIFY(git.clone(bare, parent + QStringLiteral("/repo"), false).ok());

    GitService cloned(parent + QStringLiteral("/repo"));
    bool ok = false;
    QString error;
    const QList<GitService::RefInfo> refs = cloned.refs(&ok, &error);
    QVERIFY2(ok, qPrintable(error));

    QStringList localBranches, remotes, tags;
    QString currentBranch, mainUpstream;
    for (const GitService::RefInfo &ref : refs) {
        if (ref.type == QLatin1String("branch")) {
            localBranches.append(ref.name);
            if (ref.current)
                currentBranch = ref.name;
            if (ref.name == QLatin1String("main"))
                mainUpstream = ref.upstream;
        } else if (ref.type == QLatin1String("remote")) {
            remotes.append(ref.name);
        } else if (ref.type == QLatin1String("tag")) {
            tags.append(ref.name);
        }
    }
    QCOMPARE(localBranches, QStringList{QStringLiteral("main")});
    QVERIFY(currentBranch == QLatin1String("main"));
    QCOMPARE(mainUpstream, QStringLiteral("origin/main"));
    // remote HEAD placeholders are filtered out
    QVERIFY(remotes.contains(QStringLiteral("origin/main")));
    QVERIFY(remotes.contains(QStringLiteral("origin/feature")));
    QVERIFY(!remotes.contains(QStringLiteral("origin/HEAD")));
    QVERIFY(tags.isEmpty());
}

void tst_GitService::dirtyState()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);
    bool ok = false;
    QVERIFY(!git.isDirty(&ok));
    QVERIFY(ok);

    // untracked files alone do not make the tree dirty
    QVERIFY(writeFile(dir, QStringLiteral("new.txt"), QStringLiteral("x\n")));
    QVERIFY(!git.isDirty());

    // tracked modifications do
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("changed\n")));
    QVERIFY(git.isDirty());

    // ... and so do staged changes
    QVERIFY(gitRun(dir, {QStringLiteral("add"), QStringLiteral("file.txt")}));
    QVERIFY(git.isDirty());

    // back to clean: unstage + restore the worktree and drop the untracked file
    QVERIFY(git.revertPaths({QStringLiteral("file.txt")}).ok());
    QVERIFY(gitRun(dir, {QStringLiteral("clean"), QStringLiteral("-f"), QStringLiteral("--"), QStringLiteral("new.txt")}));
    QVERIFY(!git.isDirty());
}

void tst_GitService::switchAndTrackingBranch()
{
    const QString bare = makeBareFixture();
    requireRepo(bare);
    const QString parent = m_temp->filePath(QStringLiteral("clones"));
    QVERIFY(QDir().mkpath(parent));
    GitService setup(parent);
    QVERIFY(setup.clone(bare, parent + QStringLiteral("/repo"), false).ok());

    GitService git(parent + QStringLiteral("/repo"));
    QCOMPARE(git.currentBranch(), QStringLiteral("main"));

    // switching to a remote ref creates a local tracking branch
    const GitService::Result tracking = git.createTrackingBranch(QStringLiteral("origin/feature"));
    QVERIFY2(tracking.ok(), qPrintable(tracking.combinedError()));
    QCOMPARE(git.currentBranch(), QStringLiteral("feature"));
    bool found = false;
    QCOMPARE(git.configGet(QStringLiteral("branch.feature.remote"), &found), QStringLiteral("origin"));
    QVERIFY(found);

    // switching back to an existing local branch works
    const GitService::Result back = git.switchBranch(QStringLiteral("main"));
    QVERIFY2(back.ok(), qPrintable(back.combinedError()));
    QCOMPARE(git.currentBranch(), QStringLiteral("main"));

    // switching to a non-existing branch fails with git's error
    const GitService::Result missing = git.switchBranch(QStringLiteral("no-such-branch"));
    QVERIFY(!missing.ok());
    QVERIFY(!missing.combinedError().isEmpty());
}

void tst_GitService::mergeFastForward()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    // feature is simply ahead of main: merge fast-forwards
    QVERIFY(gitRun(dir, {QStringLiteral("branch"), QStringLiteral("feature")}));
    QVERIFY(gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("feature")}));
    QVERIFY(writeFile(dir, QStringLiteral("feature.txt"), QStringLiteral("f\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("add"), QStringLiteral("feature.txt")}));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("Feature work")}));
    QVERIFY(gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("main")}));

    GitService git(dir);
    const GitService::Result r = git.merge(QStringLiteral("feature"), GitService::MergeStrategy::Default);
    QVERIFY2(r.ok(), qPrintable(r.combinedError()));
    QVERIFY(!git.mergeInProgress());
    bool ok = false;
    QVERIFY(git.unmergedFiles(&ok).isEmpty());
    QVERIFY(ok);
    QVERIFY(QFileInfo::exists(dir + QStringLiteral("/feature.txt")));
}

void tst_GitService::mergeConflictAndAbort()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    // diverged branches touching the same line -> conflict
    QVERIFY(gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("feature")}));
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("feature\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Feature side")}));
    QVERIFY(gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("main")}));
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("main\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Main side")}));

    GitService git(dir);
    const GitService::Result r = git.merge(QStringLiteral("feature"), GitService::MergeStrategy::Default);
    QVERIFY(!r.ok());

    QVERIFY(git.mergeInProgress());
    bool ok = false;
    QString error;
    const QList<GitService::StatusEntry> unmerged = git.unmergedFiles(&ok, &error);
    QVERIFY(ok);
    QCOMPARE(unmerged.size(), 1);
    QCOMPARE(unmerged.at(0).path, QStringLiteral("file.txt"));
    QVERIFY(unmerged.at(0).conflicted());

    // --ff-only cannot merge diverged branches either
    const GitService::Result ffOnly = git.merge(QStringLiteral("feature"),
                                                 GitService::MergeStrategy::FastForwardOnly);
    QVERIFY(!ffOnly.ok());

    const GitService::Result abort = git.mergeAbort();
    QVERIFY2(abort.ok(), qPrintable(abort.combinedError()));
    QVERIFY(!git.mergeInProgress());
    QVERIFY(git.unmergedFiles(&ok).isEmpty());
    QVERIFY(ok);
    QCOMPARE(git.currentBranch(), QStringLiteral("main"));
}

void tst_GitService::rebaseConflictAndAbort()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    // diverged branches touching the same line -> rebase stops with a conflict
    QVERIFY(gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("feature")}));
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("feature\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Feature side")}));
    QVERIFY(gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("main")}));
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("main\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Main side")}));
    QVERIFY(gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("feature")}));

    GitService git(dir);
    const GitService::Result r = git.rebase(QStringLiteral("main"));
    QVERIFY(!r.ok());

    QVERIFY(git.rebaseInProgress());
    bool ok = false;
    const QList<GitService::StatusEntry> unmerged = git.unmergedFiles(&ok);
    QVERIFY(ok);
    QCOMPARE(unmerged.size(), 1);
    QCOMPARE(unmerged.at(0).path, QStringLiteral("file.txt"));

    const GitService::Result abort = git.rebaseAbort();
    QVERIFY2(abort.ok(), qPrintable(abort.combinedError()));
    QVERIFY(!git.rebaseInProgress());
    QVERIFY(git.unmergedFiles(&ok).isEmpty());
    QVERIFY(ok);
    QCOMPARE(git.currentBranch(), QStringLiteral("feature"));
}

void tst_GitService::revertSelectedPaths()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);

    GitService git(dir);
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\nchanged\n")));

    // restore the modified path from HEAD
    const GitService::Result r = git.revertPaths({QStringLiteral("file.txt")});
    QVERIFY2(r.ok(), qPrintable(r.combinedError()));
    bool ok = false;
    QVERIFY(git.status(&ok).isEmpty());
    QVERIFY(ok);

    // restore from a specified revision
    const QString firstSha = git.headSha();
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("second\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Second version")}));
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("third\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Third version")}));
    QVERIFY(git.revertPaths({QStringLiteral("file.txt")}, firstSha).ok());

    QFile file(dir + QStringLiteral("/file.txt"));
    QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
    QCOMPARE(QString::fromUtf8(file.readAll()), QStringLiteral("initial\n"));
    file.close();

    // empty selection is refused
    QVERIFY(!git.revertPaths({}).ok());
}

void tst_GitService::cleanupDryRunAndClean()
{
    const QString dir = makeRepo();
    requireRepo(dir);
    // ignore rule must be committed, otherwise .gitignore itself shows up as untracked
    QVERIFY(writeFile(dir, QStringLiteral(".gitignore"), QStringLiteral("*.ign\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("add"), QStringLiteral(".gitignore")}));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("Ignore rules")}));
    QVERIFY(writeFile(dir, QStringLiteral("untracked.txt"), QStringLiteral("x\n")));
    const QString untrackedDir = dir + QStringLiteral("/untracked_dir");
    QVERIFY(QDir().mkpath(untrackedDir));
    QVERIFY(writeFile(untrackedDir, QStringLiteral("inner.txt"), QStringLiteral("y\n")));
    QVERIFY(writeFile(dir, QStringLiteral("junk.ign"), QStringLiteral("z\n")));

    GitService git(dir);
    bool ok = false;
    QString error;
    const QList<GitService::CleanItem> items = git.cleanPreview(&ok, &error);
    QVERIFY2(ok, qPrintable(error));
    QCOMPARE(items.size(), 3);

    // untracked entries come first (files before directories in git's
    // listing), then the ignored ones
    QCOMPARE(items.at(0).path, QStringLiteral("untracked.txt"));
    QCOMPARE(items.at(0).kind, GitService::CleanItem::UntrackedFile);
    QCOMPARE(items.at(0).groupText(), QStringLiteral("Untracked files"));
    QCOMPARE(items.at(1).path, QStringLiteral("untracked_dir/"));
    QCOMPARE(items.at(1).kind, GitService::CleanItem::UntrackedDir);
    QVERIFY(items.at(1).isDir());
    QCOMPARE(items.at(2).path, QStringLiteral("junk.ign"));
    QCOMPARE(items.at(2).kind, GitService::CleanItem::IgnoredEntry);
    QCOMPARE(items.at(2).groupText(), QStringLiteral("Ignored files"));

    // clean only the untracked file first: dir and ignored entry survive
    QVERIFY(git.clean({QStringLiteral("untracked.txt")}, false).ok());
    QVERIFY(!QFileInfo::exists(dir + QStringLiteral("/untracked.txt")));
    QVERIFY(QFileInfo::exists(untrackedDir + QStringLiteral("/inner.txt")));
    QVERIFY(QFileInfo::exists(dir + QStringLiteral("/junk.ign")));

    // then the directory (recursive) and the ignored file
    QVERIFY(git.clean({QStringLiteral("untracked_dir/")}, false).ok());
    QVERIFY(!QFileInfo::exists(untrackedDir));
    QVERIFY(git.clean({QStringLiteral("junk.ign")}, true).ok());
    QVERIFY(!QFileInfo::exists(dir + QStringLiteral("/junk.ign")));

    QVERIFY(git.cleanPreview(&ok).isEmpty());
    QVERIFY(ok);
    // empty selection is refused
    QVERIFY(!git.clean({}, false).ok());
}

void tst_GitService::tagOperations()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);
    const QString firstSha = git.headSha();
    QVERIFY(!firstSha.isEmpty());

    bool ok = false;
    QVERIFY(git.tags(&ok).isEmpty());
    QVERIFY(ok);

    // lightweight tag at HEAD and annotated tag at a specific revision
    QVERIFY(git.createTag(QStringLiteral("v1.0")).ok());
    // (blank line before the body: %(contents:subject) is the first paragraph)
    QVERIFY(git.createTag(QStringLiteral("annotated"), firstSha,
                          QStringLiteral("Release notes\n\nMore detail")).ok());

    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\nv2\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Second")}));
    QVERIFY(git.createTag(QStringLiteral("v1.1"), QString(), QStringLiteral("v1.1 message")).ok());

    const QList<GitService::TagInfo> tags = git.tags(&ok);
    QVERIFY(ok);
    QCOMPARE(tags.size(), 3);
    QCOMPARE(tags.at(0).name, QStringLiteral("annotated"));
    QCOMPARE(tags.at(1).name, QStringLiteral("v1.0"));
    QCOMPARE(tags.at(2).name, QStringLiteral("v1.1"));

    const GitService::TagInfo &annotated = tags.at(0);
    QVERIFY(annotated.annotated);
    QCOMPARE(annotated.subject, QStringLiteral("Release notes"));
    QCOMPARE(annotated.target, firstSha);

    const GitService::TagInfo &lightweight = tags.at(1);
    QVERIFY(!lightweight.annotated);
    QCOMPARE(lightweight.target, firstSha);

    // deleting works and unknown tags fail with git's error
    QVERIFY(git.deleteTag(QStringLiteral("v1.0")).ok());
    QVERIFY(!git.deleteTag(QStringLiteral("never-set")).ok());
    const QList<GitService::TagInfo> after = git.tags(&ok);
    QVERIFY(ok);
    QCOMPARE(after.size(), 2);
    QVERIFY(git.createTag(QStringLiteral("v1.0")).ok()); // re-usable after delete
}

void tst_GitService::stashOperations()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);
    bool ok = false;

    // stashing a clean tree does nothing and reports success (git's exit
    // code is 0 with "No local changes to save")
    const GitService::Result clean = git.stashSave(QString(), false, false);
    QVERIFY2(clean.ok(), qPrintable(clean.combinedError()));

    QVERIFY(git.stashList(&ok).isEmpty());
    QVERIFY(ok);

    // stash a tracked modification with a message
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\nmodified\n")));
    const GitService::Result save = git.stashSave(QStringLiteral("my work"), false, false);
    QVERIFY2(save.ok(), qPrintable(save.combinedError()));
    QList<GitService::StatusEntry> status = git.status(&ok);
    QVERIFY(ok);
    QVERIFY(status.isEmpty());

    const QList<GitService::StashInfo> stashes = git.stashList(&ok);
    QVERIFY(ok);
    QCOMPARE(stashes.size(), 1);
    QCOMPARE(stashes.at(0).index, 0);
    QCOMPARE(stashes.at(0).branch, QStringLiteral("main"));
    QVERIFY(stashes.at(0).subject.contains(QStringLiteral("my work")));
    QVERIFY(!stashes.at(0).sha.isEmpty());

    // apply: the change is back, the stash stays in the list
    const GitService::Result apply = git.stashApply(0);
    QVERIFY2(apply.ok(), qPrintable(apply.combinedError()));
    status = git.status(&ok);
    QVERIFY(ok);
    QCOMPARE(status.size(), 1);
    QCOMPARE(git.stashList(&ok).size(), 1);
    QVERIFY(ok);

    // drop: the stash is gone
    QVERIFY(git.stashDrop(0).ok());
    QVERIFY(git.stashList(&ok).isEmpty());
    QVERIFY(ok);

    // pop: change restored and stash removed in one step
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\nmodified\n")));
    QVERIFY(git.stashSave(QString(), false, false).ok());
    const GitService::Result pop = git.stashPop(0);
    QVERIFY2(pop.ok(), qPrintable(pop.combinedError()));
    status = git.status(&ok);
    QVERIFY(ok);
    QCOMPARE(status.size(), 1);
    QVERIFY(git.stashList(&ok).isEmpty());
    QVERIFY(ok);

    // include-untracked takes untracked files into the stash
    QVERIFY(writeFile(dir, QStringLiteral("new.txt"), QStringLiteral("untracked\n")));
    QVERIFY(git.stashSave(QString(), false, true).ok());
    QVERIFY(!QFileInfo::exists(dir + QStringLiteral("/new.txt")));
    QVERIFY(git.stashPop(0).ok());
    QVERIFY(QFileInfo::exists(dir + QStringLiteral("/new.txt")));
}

void tst_GitService::stashKeepIndex()
{
    // Explicit regression test for the --keep-index pass-through (a README
    // hygiene item: the suite claimed keep-index coverage it did not have).
    // git stash push --keep-index stashes all local modifications but leaves
    // the staged content intact in the index AND the work tree; only the
    // unstaged delta on top disappears into the stash.
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);
    bool ok = false;

    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\nstaged\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("add"), QStringLiteral("file.txt")}));
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\nstaged\nworktree\n")));

    const GitService::Result save = git.stashSave(QStringLiteral("keep index"), true, false);
    QVERIFY2(save.ok(), qPrintable(save.combinedError()));

    // the staged content survived in the work tree file
    QFile kept(QDir(dir).filePath(QStringLiteral("file.txt")));
    QVERIFY(kept.open(QIODevice::ReadOnly));
    const QString content = QString::fromUtf8(kept.readAll());
    kept.close();
    QCOMPARE(content, QStringLiteral("initial\nstaged\n"));

    // ... and is still staged: "M " with no work-tree changes on top
    const QList<GitService::StatusEntry> status = git.status(&ok);
    QVERIFY(ok);
    QCOMPARE(status.size(), 1);
    QCOMPARE(status.at(0).path, QStringLiteral("file.txt"));
    QVERIFY(status.at(0).staged());
    QVERIFY(!status.at(0).hasWorktreeChanges());

    // the stash entry holds the full state (staged + the unstaged delta)
    const QList<GitService::StashInfo> stashes = git.stashList(&ok);
    QVERIFY(ok);
    QCOMPARE(stashes.size(), 1);
    QVERIFY(stashes.at(0).subject.contains(QStringLiteral("keep index")));
    const GitService::Result shown = GitService::runIn(dir,
        {QStringLiteral("stash"), QStringLiteral("show"), QStringLiteral("-p")});
    QVERIFY(shown.ok());
    QVERIFY(shown.stdOut.contains(QStringLiteral("worktree")));

    // drop it to leave the fixture clean for the next test
    QVERIFY(git.stashDrop(0).ok());
}

void tst_GitService::renameOperation()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);

    const GitService::Result r = git.move(QStringLiteral("file.txt"), QStringLiteral("renamed.txt"));
    QVERIFY2(r.ok(), qPrintable(r.combinedError()));
    bool ok = false;
    const QList<GitService::StatusEntry> entries = git.status(&ok);
    QVERIFY(ok);
    QCOMPARE(entries.size(), 1);
    QCOMPARE(entries.at(0).path, QStringLiteral("renamed.txt"));
    QCOMPARE(entries.at(0).oldPath, QStringLiteral("file.txt"));
    QVERIFY(entries.at(0).staged());
    QCOMPARE(entries.at(0).statusText(), QStringLiteral("Renamed"));

    // missing source fails
    QVERIFY(!git.move(QStringLiteral("missing.txt"), QStringLiteral("x.txt")).ok());
    // empty arguments are refused
    QVERIFY(!git.move(QString(), QStringLiteral("x.txt")).ok());
}

void tst_GitService::ignoreOperations()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);

    QVERIFY(git.ignore(QStringLiteral("*.log"), GitService::IgnoreTarget::Repo).ok());
    QFile gitignore(dir + QStringLiteral("/.gitignore"));
    QVERIFY(gitignore.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString gitignoreText = QString::fromUtf8(gitignore.readAll());
    gitignore.close();
    QVERIFY(gitignoreText.contains(QStringLiteral("*.log")));

    QVERIFY(git.ignore(QStringLiteral("secret.txt"), GitService::IgnoreTarget::LocalOnly).ok());
    QFile exclude(dir + QStringLiteral("/.git/info/exclude"));
    QVERIFY(exclude.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString excludeText = QString::fromUtf8(exclude.readAll());
    exclude.close();
    QVERIFY(excludeText.contains(QStringLiteral("secret.txt")));

    // appending again does not merge lines
    QVERIFY(git.ignore(QStringLiteral("*.tmp"), GitService::IgnoreTarget::Repo).ok());
    QVERIFY(gitignore.open(QIODevice::ReadOnly | QIODevice::Text));
    const QStringList lines = QString::fromUtf8(gitignore.readAll())
                                  .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    gitignore.close();
    const QStringList expected = {QStringLiteral("*.log"), QStringLiteral("*.tmp")};
    QCOMPARE(lines, expected);

    // empty pattern is refused
    QVERIFY(!git.ignore(QString(), GitService::IgnoreTarget::Repo).ok());

    // writing to a missing file adds the missing newline first
    QVERIFY(writeFile(dir, QStringLiteral("nonewline"), QStringLiteral("x")));
    QFile raw(dir + QStringLiteral("/.gitignore"));
    QVERIFY(raw.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate));
    raw.write("no-newline-at-eof");
    raw.close();
    QVERIFY(git.ignore(QStringLiteral("next"), GitService::IgnoreTarget::Repo).ok());
    QVERIFY(raw.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString rawText = QString::fromUtf8(raw.readAll());
    raw.close();
    QVERIFY(rawText.contains(QStringLiteral("no-newline-at-eof\nnext\n")));
}

void tst_GitService::patternMatching()
{
    // basename-style globs match at any depth
    QVERIFY(GitService::patternMatchesPath(QStringLiteral("*.o"), QStringLiteral("foo.o")));
    QVERIFY(GitService::patternMatchesPath(QStringLiteral("*.o"), QStringLiteral("sub/dir/bar.o")));
    QVERIFY(!GitService::patternMatchesPath(QStringLiteral("*.o"), QStringLiteral("foo.c")));
    QVERIFY(GitService::patternMatchesPath(QStringLiteral("build"), QStringLiteral("build")));
    QVERIFY(GitService::patternMatchesPath(QStringLiteral("build"), QStringLiteral("sub/build")));
    QVERIFY(!GitService::patternMatchesPath(QStringLiteral("build"), QStringLiteral("buildx")));

    // directory-only patterns
    QVERIFY(GitService::patternMatchesPath(QStringLiteral("build/"), QStringLiteral("build/")));
    QVERIFY(!GitService::patternMatchesPath(QStringLiteral("build/"), QStringLiteral("build.txt")));

    // leading slash (or an inner slash) anchors at the repository root
    QVERIFY(GitService::patternMatchesPath(QStringLiteral("/build"), QStringLiteral("build")));
    QVERIFY(!GitService::patternMatchesPath(QStringLiteral("/build"), QStringLiteral("sub/build")));
    QVERIFY(GitService::patternMatchesPath(QStringLiteral("docs/*.md"), QStringLiteral("docs/readme.md")));
    QVERIFY(!GitService::patternMatchesPath(QStringLiteral("docs/*.md"), QStringLiteral("other/readme.md")));

    // ** spans directories
    QVERIFY(GitService::patternMatchesPath(QStringLiteral("**/tmp"), QStringLiteral("a/b/tmp")));
    QVERIFY(GitService::patternMatchesPath(QStringLiteral("a/**"), QStringLiteral("a/b/c.txt")));

    // ? is a single character within a path component
    QVERIFY(GitService::patternMatchesPath(QStringLiteral("file?.txt"), QStringLiteral("file1.txt")));
    QVERIFY(!GitService::patternMatchesPath(QStringLiteral("file?.txt"), QStringLiteral("file10.txt")));

    QVERIFY(!GitService::patternMatchesPath(QString(), QStringLiteral("x")));
    QVERIFY(!GitService::patternMatchesPath(QStringLiteral("*"), QString()));
}

void tst_GitService::exportOperations()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    GitService git(dir);
    const QString sha = git.headSha();
    QVERIFY(!sha.isEmpty());

    // tar: valid tar magic at offset 257
    const QString tarPath = m_temp->filePath(QStringLiteral("export.tar"));
    const GitService::Result tar = git.exportRevision(QStringLiteral("HEAD"), GitService::ExportFormat::Tar, tarPath);
    QVERIFY2(tar.ok(), qPrintable(tar.combinedError()));
    QFile tarFile(tarPath);
    QVERIFY(tarFile.open(QIODevice::ReadOnly));
    QVERIFY(tarFile.seek(257));
    QCOMPARE(tarFile.read(5), QByteArray("ustar"));
    tarFile.close();

    // zip: local file header magic
    const QString zipPath = m_temp->filePath(QStringLiteral("export.zip"));
    const GitService::Result zip = git.exportRevision(QStringLiteral("HEAD"), GitService::ExportFormat::Zip, zipPath);
    QVERIFY2(zip.ok(), qPrintable(zip.combinedError()));
    QFile zipFile(zipPath);
    QVERIFY(zipFile.open(QIODevice::ReadOnly));
    QCOMPARE(zipFile.read(2), QByteArray("PK"));
    zipFile.close();

    // directory: the tree is unpacked into the target directory
    const QString dirTarget = m_temp->filePath(QStringLiteral("exportdir"));
    const GitService::Result dirExport = git.exportRevision(sha, GitService::ExportFormat::Dir, dirTarget);
    QVERIFY2(dirExport.ok(), qPrintable(dirExport.combinedError()));
    QFile extracted(dirTarget + QStringLiteral("/file.txt"));
    QVERIFY(extracted.open(QIODevice::ReadOnly | QIODevice::Text));
    QCOMPARE(QString::fromUtf8(extracted.readAll()), QStringLiteral("initial\n"));
    extracted.close();
    // the temporary archive is cleaned up
    QVERIFY(!QFileInfo::exists(dirTarget + QStringLiteral("/.tgit-export.tar")));

    // invalid revisions and empty targets are refused
    QVERIFY(!git.exportRevision(QStringLiteral("no-such-rev"), GitService::ExportFormat::Tar,
                                m_temp->filePath(QStringLiteral("x.tar"))).ok());
    QVERIFY(!git.exportRevision(QStringLiteral("HEAD"), GitService::ExportFormat::Tar, QString()).ok());

    QCOMPARE(GitService::exportFileSuffix(GitService::ExportFormat::Tar), QStringLiteral(".tar"));
    QCOMPARE(GitService::exportFileSuffix(GitService::ExportFormat::Zip), QStringLiteral(".zip"));
    QCOMPARE(GitService::exportFileSuffix(GitService::ExportFormat::Dir), QString());
}

void tst_GitService::mergetoolOperation()
{
    const QString dir = makeRepoWithCommit();
    requireRepo(dir);
    // conflict state
    QVERIFY(gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("feature")}));
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("feature\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Feature side")}));
    QVERIFY(gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("main")}));
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("main\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Main side")}));

    GitService git(dir);
    QVERIFY(!git.merge(QStringLiteral("feature"), GitService::MergeStrategy::Default).ok());

    // a fake merge tool that "resolves" the file; mergetool honors merge.tool
    QVERIFY(gitRun(dir, {QStringLiteral("config"), QStringLiteral("merge.tool"), QStringLiteral("tgit-test")}));
    QVERIFY(gitRun(dir, {QStringLiteral("config"), QStringLiteral("mergetool.tgit-test.cmd"),
                         QStringLiteral("echo resolved > \"$MERGED\"")}));
    QVERIFY(gitRun(dir, {QStringLiteral("config"), QStringLiteral("mergetool.tgit-test.trustExitCode"), QStringLiteral("true")}));

    // the command shape matches the documented contract
    const QStringList expectedToolArgs = {QStringLiteral("mergetool"), QStringLiteral("--no-prompt"),
                                          QStringLiteral("--"), QStringLiteral("file.txt")};
    QCOMPARE(GitService::mergetoolArgs(QStringLiteral("file.txt")), expectedToolArgs);

    const GitService::Result r = git.mergetoolSync(QStringLiteral("file.txt"));
    QVERIFY2(r.ok(), qPrintable(r.combinedError()));

    QFile file(dir + QStringLiteral("/file.txt"));
    QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
    QVERIFY(file.readAll().contains("resolved"));
    file.close();

    // after a successful mergetool run the conflict is resolved
    bool ok = false;
    const QList<GitService::StatusEntry> unmerged = git.unmergedFiles(&ok);
    QVERIFY(ok);
    QVERIFY(unmerged.isEmpty());
}

QTEST_GUILESS_MAIN(tst_GitService)
#include "tst_gitservice.moc"
