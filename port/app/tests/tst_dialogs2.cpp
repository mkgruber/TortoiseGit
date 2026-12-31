#include <functional>

#include <QtTest>
#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QComboBox>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTableView>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include "commithistory.h"
#include "gitservice.h"
#include "models/LogModel.h"
#include "version.h"
#include "dialogs/CleanupDialog.h"
#include "dialogs/CloneDialog.h"
#include "dialogs/ConflictListDialog.h"
#include "dialogs/ExportDialog.h"
#include "dialogs/IgnoreDialog.h"
#include "dialogs/MergeDialog.h"
#include "dialogs/RebaseDialog.h"
#include "dialogs/RenameDialog.h"
#include "dialogs/ResolveDialog.h"
#include "dialogs/RevertDialog.h"
#include "dialogs/SettingsDialog.h"
#include "dialogs/StashManagerDialog.h"
#include "dialogs/SwitchDialog.h"
#include "dialogs/TagManagerDialog.h"
#include "dialogs/LogDialog.h"

// Phase-2 dialog suite: every new dialog must construct offscreen and wire
// to GitService against fixture repositories in QTemporaryDir (QT_QPA_...
// offscreen; no X server). Modal confirmation boxes are deliberately not
// driven from here; the destructive paths they guard (git clean, stash drop,
// tag delete) are covered by tst_gitservice at the service layer.
class tst_Dialogs2 : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    void commitHistoryFile();
    void ignorePatternForPath();
    void cloneDialogPrefill();
    void cloneDialogEndToEnd();
    void switchDialog();
    void mergeDialogConflictEndToEnd();
    void conflictListDialog();
    void rebaseDialog();
    void revertDialog();
    void cleanupDialogPreview();
    void resolveDialogMarkResolved();
    void tagManagerDialog();
    void stashManagerDialog();
    void stashManagerKeepIndex();
    void renameDialog();
    void ignoreDialog();
    void exportDialog();
    void settingsExternalToolsTab();
    void logDialogContextMenuActions();

private:
    QString makeRepo();                // clean repo, one commit, main branch
    QString makeRepoWithBranches();    // ... plus feature branch, one dirty file
    QString makeConflictingBranches(); // diverged commits on main/feature, clean tree
    QString makeRepoWithConflict();    // merge left a conflict in file.txt
    QString makeBareOrigin();
    void requireRepo(const QString &dir);
    static bool gitRun(const QString &dir, const QStringList &args);
    static bool writeFile(const QString &dir, const QString &name, const QString &content);
    static bool waitFor(std::function<bool()> predicate, int timeoutMs);

    std::unique_ptr<QTemporaryDir> m_temp;
};

void tst_Dialogs2::initTestCase()
{
    // Keep QStandardPaths-backed state (the commit-message history) out of
    // the real user configuration directory.
    QStandardPaths::setTestModeEnabled(true);
}

void tst_Dialogs2::init()
{
    m_temp = std::make_unique<QTemporaryDir>();
    QVERIFY(m_temp->isValid());
}

void tst_Dialogs2::cleanup()
{
    m_temp.reset();
}

bool tst_Dialogs2::gitRun(const QString &dir, const QStringList &args)
{
    return GitService::runIn(dir, args).ok();
}

bool tst_Dialogs2::writeFile(const QString &dir, const QString &name, const QString &content)
{
    QFile file(QDir(dir).filePath(name));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    file.write(content.toUtf8());
    return true;
}

QString tst_Dialogs2::makeRepo()
{
    const QString dir = m_temp->filePath(QStringLiteral("repo"));
    if (!QDir().mkpath(dir))
        return QString();
    if (!gitRun(dir, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("Test User")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("test@example.com")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\n")))
        return QString();
    if (!gitRun(dir, {QStringLiteral("add"), QStringLiteral("file.txt")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("Initial commit")}))
        return QString();
    return dir;
}

QString tst_Dialogs2::makeRepoWithBranches()
{
    const QString dir = makeRepo();
    if (dir.isEmpty())
        return QString();
    if (!gitRun(dir, {QStringLiteral("branch"), QStringLiteral("feature")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\nmodified\n")))
        return QString();
    return dir;
}

QString tst_Dialogs2::makeConflictingBranches()
{
    // main and feature both changed file.txt after the initial commit; the
    // work tree is clean so a merge can be started (it will conflict).
    const QString dir = makeRepo();
    if (dir.isEmpty())
        return QString();
    if (!gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("feature")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("feature\n")))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Feature side")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("main")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("main\n")))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Main side")}))
        return QString();
    return dir;
}

QString tst_Dialogs2::makeRepoWithConflict()
{
    const QString dir = makeRepo();
    if (dir.isEmpty())
        return QString();
    if (!gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("feature")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("feature\n")))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Feature side")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("main")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("main\n")))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("Main side")}))
        return QString();

    GitService git(dir);
    git.merge(QStringLiteral("feature"), GitService::MergeStrategy::Default);
    return dir;
}

QString tst_Dialogs2::makeBareOrigin()
{
    const QString source = makeRepo();
    if (source.isEmpty())
        return QString();
    const QString bare = m_temp->filePath(QStringLiteral("origin.git"));
    if (!gitRun(source, {QStringLiteral("clone"), QStringLiteral("--bare"), source, bare}))
        return QString();
    return bare;
}

void tst_Dialogs2::requireRepo(const QString &dir)
{
    QVERIFY2(!dir.isEmpty(), "fixture repository could not be created");
}

bool tst_Dialogs2::waitFor(std::function<bool()> predicate, int timeoutMs)
{
    QDeadlineTimer deadline(timeoutMs);
    while (!deadline.hasExpired()) {
        if (predicate())
            return true;
        QTest::qWait(50);
    }
    return predicate();
}

void tst_Dialogs2::commitHistoryFile()
{
    const QString path = m_temp->filePath(QStringLiteral("history.txt"));

    QVERIFY(CommitHistory::load(path).isEmpty());   // missing file is empty, not an error

    CommitHistory::append(QStringLiteral("first message"), path);
    CommitHistory::append(QStringLiteral("second\nmulti line"), path);
    const QStringList loaded = CommitHistory::load(path);
    QCOMPARE(loaded, QStringList({QStringLiteral("second\nmulti line"), QStringLiteral("first message")}));

    // re-appending moves the message to the front instead of duplicating it
    CommitHistory::append(QStringLiteral("first message"), path);
    QCOMPARE(CommitHistory::load(path),
             QStringList({QStringLiteral("first message"), QStringLiteral("second\nmulti line")}));

    // the list is capped at CommitHistory::MaxEntries (25)
    for (int i = 0; i < CommitHistory::MaxEntries + 10; ++i)
        CommitHistory::append(QStringLiteral("msg %1").arg(i), path);
    const QStringList capped = CommitHistory::load(path);
    QCOMPARE(capped.size(), CommitHistory::MaxEntries);
    QCOMPARE(capped.first(), QStringLiteral("msg %1").arg(CommitHistory::MaxEntries + 9));
    QVERIFY(!capped.contains(QStringLiteral("msg 0")));

    // empty messages are ignored
    CommitHistory::append(QString(), path);
    QCOMPARE(CommitHistory::load(path), capped);

    // the default path lives in QStandardPaths AppConfigLocation
    QVERIFY(!CommitHistory::defaultFilePath().isEmpty());
}

void tst_Dialogs2::ignorePatternForPath()
{
    QCOMPARE(IgnoreDialog::patternForPath(QStringLiteral("file.txt"), false),
             QStringLiteral("/file.txt"));
    QCOMPARE(IgnoreDialog::patternForPath(QStringLiteral("dir/file.txt"), false),
             QStringLiteral("/dir/file.txt"));
    QCOMPARE(IgnoreDialog::patternForPath(QStringLiteral("file.txt"), true),
             QStringLiteral("*.txt"));
    QCOMPARE(IgnoreDialog::patternForPath(QStringLiteral("file"), true), QString());
    QCOMPARE(IgnoreDialog::patternForPath(QString(), false), QString());
}

void tst_Dialogs2::cloneDialogPrefill()
{
    GitService git;   // no work tree yet
    CloneDialog dialog(&git, QStringLiteral("https://example.com/repo.git"),
                       QStringLiteral("/tmp/repo"));

    auto *urlEdit = dialog.findChild<QLineEdit *>(QStringLiteral("urlEdit"));
    QVERIFY(urlEdit);
    QCOMPARE(urlEdit->text(), QStringLiteral("https://example.com/repo.git"));

    auto *targetEdit = dialog.findChild<QLineEdit *>(QStringLiteral("targetEdit"));
    QVERIFY(targetEdit);
    QCOMPARE(targetEdit->text(), QStringLiteral("/tmp/repo"));

    QVERIFY(dialog.findChild<QCheckBox *>(QStringLiteral("recursiveCheck")));
    QVERIFY(dialog.findChild<QPlainTextEdit *>(QStringLiteral("outputView")));
    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("cloneButton")));
    QVERIFY(dialog.findChild<QLabel *>(QStringLiteral("statusLabel")));
}

void tst_Dialogs2::cloneDialogEndToEnd()
{
    const QString bare = makeBareOrigin();
    requireRepo(bare);

    GitService git;
    const QString target = m_temp->filePath(QStringLiteral("cloned-repo"));
    CloneDialog dialog(&git, bare, target);

    auto *cloneButton = dialog.findChild<QPushButton *>(QStringLiteral("cloneButton"));
    QVERIFY(cloneButton);
    cloneButton->click();

    auto *statusLabel = dialog.findChild<QLabel *>(QStringLiteral("statusLabel"));
    QVERIFY(statusLabel);
    QVERIFY2(waitFor([&statusLabel]() {
        return statusLabel->text().contains(QStringLiteral("Cloned"));
    }, 60000), "git clone did not finish");

    QVERIFY(QFileInfo::exists(target + QStringLiteral("/file.txt")));
    GitService cloned(target);
    QCOMPARE(cloned.currentBranch(), QStringLiteral("main"));
}

void tst_Dialogs2::switchDialog()
{
    const QString dir = makeRepoWithBranches();
    requireRepo(dir);
    GitService git(dir);

    SwitchDialog dialog(&git);

    auto *refCombo = dialog.findChild<QComboBox *>(QStringLiteral("refCombo"));
    QVERIFY(refCombo);
    QVERIFY(refCombo->count() >= 2);
    QStringList names;
    for (int i = 0; i < refCombo->count(); ++i)
        names << refCombo->itemData(i, Qt::UserRole).toString();
    QVERIFY(names.contains(QStringLiteral("main")));
    QVERIFY(names.contains(QStringLiteral("feature")));
    QVERIFY(names.contains(QStringLiteral("origin/HEAD")) == false);

    // the fixture has an uncommitted modification: dirty state detected
    auto *dirtyLabel = dialog.findChild<QLabel *>(QStringLiteral("dirtyLabel"));
    QVERIFY(dirtyLabel);
    QVERIFY(dirtyLabel->text().contains(QStringLiteral("local changes")));

    auto *stashCheck = dialog.findChild<QCheckBox *>(QStringLiteral("stashCheck"));
    QVERIFY(stashCheck);
    QVERIFY(stashCheck->isEnabled());
    QVERIFY(stashCheck->isChecked());

    QVERIFY(dialog.findChild<QLineEdit *>(QStringLiteral("revEdit")));
    QVERIFY(dialog.findChild<QPlainTextEdit *>(QStringLiteral("outputView")));
    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("switchButton")));
}

void tst_Dialogs2::mergeDialogConflictEndToEnd()
{
    const QString dir = makeConflictingBranches();
    requireRepo(dir);
    GitService git(dir);

    MergeDialog dialog(&git);
    QVERIFY(dialog.findChild<QComboBox *>(QStringLiteral("refCombo")));
    QVERIFY(dialog.findChild<QLineEdit *>(QStringLiteral("revEdit")));

    auto *strategyCombo = dialog.findChild<QComboBox *>(QStringLiteral("strategyCombo"));
    QVERIFY(strategyCombo);
    QCOMPARE(strategyCombo->count(), 4);   // default, ff-only, no-ff, squash

    auto *mergeButton = dialog.findChild<QPushButton *>(QStringLiteral("mergeButton"));
    QVERIFY(mergeButton);

    // merge feature (conflicting) through the dialog's streaming path
    auto *refCombo = dialog.findChild<QComboBox *>(QStringLiteral("refCombo"));
    const int featureIndex = refCombo->findText(QStringLiteral("feature"));
    QVERIFY(featureIndex >= 0);
    refCombo->setCurrentIndex(featureIndex);
    mergeButton->click();

    auto *statusLabel = dialog.findChild<QLabel *>(QStringLiteral("statusLabel"));
    QVERIFY(statusLabel);
    QVERIFY2(waitFor([&dialog]() {
        return dialog.conflictsDialog() != nullptr
            && dialog.conflictsDialog()->findChild<QListWidget *>(QStringLiteral("conflictList"))->count() > 0;
    }, 60000), "the conflicts dialog did not open");

    QVERIFY(statusLabel->text().contains(QStringLiteral("conflict")));
    QVERIFY(git.mergeInProgress());

    // the conflicts dialog lists the unmerged path
    auto *list = dialog.conflictsDialog()->findChild<QListWidget *>(QStringLiteral("conflictList"));
    QVERIFY(list);
    QCOMPARE(list->count(), 1);
    QCOMPARE(list->item(0)->text(), QStringLiteral("file.txt"));

    auto *abortButton = dialog.findChild<QPushButton *>(QStringLiteral("abortButton"));
    QVERIFY(abortButton);
    QVERIFY(abortButton->isEnabled());
}

void tst_Dialogs2::conflictListDialog()
{
    const QString dir = makeRepoWithConflict();
    requireRepo(dir);
    GitService git(dir);

    ConflictListDialog dialog(&git);
    auto *list = dialog.findChild<QListWidget *>(QStringLiteral("conflictList"));
    QVERIFY(list);
    QCOMPARE(list->count(), 1);
    QCOMPARE(list->item(0)->text(), QStringLiteral("file.txt"));
    QVERIFY(dialog.findChild<QLabel *>(QStringLiteral("statusLabel"))->text()
                .contains(QStringLiteral("conflicted")));
}

void tst_Dialogs2::rebaseDialog()
{
    const QString dir = makeRepoWithBranches();
    requireRepo(dir);
    GitService git(dir);

    RebaseDialog dialog(&git);
    auto *ontoCombo = dialog.findChild<QComboBox *>(QStringLiteral("ontoCombo"));
    QVERIFY(ontoCombo);
    // the current branch (main) is skipped in the "onto" picker
    for (int i = 0; i < ontoCombo->count(); ++i) {
        QVERIFY(ontoCombo->itemData(i).toString() != QStringLiteral("main"));
        QVERIFY(ontoCombo->itemData(i).toString() == QStringLiteral("feature"));
    }

    auto *abortButton = dialog.findChild<QPushButton *>(QStringLiteral("abortButton"));
    QVERIFY(abortButton);
    QVERIFY(!abortButton->isEnabled());   // no rebase in progress

    QVERIFY(dialog.findChild<QLineEdit *>(QStringLiteral("ontoRevEdit")));
    QVERIFY(dialog.findChild<QPlainTextEdit *>(QStringLiteral("outputView")));
    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("rebaseButton")));
}

void tst_Dialogs2::revertDialog()
{
    const QString dir = makeRepoWithBranches();   // has one modified tracked file
    requireRepo(dir);
    GitService git(dir);

    RevertDialog dialog(&git);

    auto *pathsTable = dialog.findChild<QTableWidget *>(QStringLiteral("pathsTable"));
    QVERIFY(pathsTable);
    QCOMPARE(pathsTable->rowCount(), 1);
    QCOMPARE(pathsTable->item(0, 0)->text(), QStringLiteral("file.txt"));
    QCOMPARE(pathsTable->item(0, 0)->checkState(), Qt::Checked);

    auto *revertButton = dialog.findChild<QPushButton *>(QStringLiteral("revertButton"));
    QVERIFY(revertButton);
    QVERIFY(revertButton->isEnabled());

    // revert through the dialog (git restore, synchronous)
    revertButton->click();
    QCOMPARE(pathsTable->rowCount(), 0);   // refreshed
    QVERIFY(!revertButton->isEnabled());

    bool ok = false;
    QVERIFY(git.status(&ok).isEmpty());
    QVERIFY(ok);
}

void tst_Dialogs2::cleanupDialogPreview()
{
    const QString dir = makeRepo();
    requireRepo(dir);
    QVERIFY(writeFile(dir, QStringLiteral(".gitignore"), QStringLiteral("*.ign\n")));
    QVERIFY(gitRun(dir, {QStringLiteral("add"), QStringLiteral(".gitignore")}));
    QVERIFY(gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("ignore rules")}));
    QVERIFY(writeFile(dir, QStringLiteral("untracked.txt"), QStringLiteral("x\n")));
    QVERIFY(QDir().mkpath(dir + QStringLiteral("/untracked_dir")));
    QVERIFY(writeFile(dir + QStringLiteral("/untracked_dir"), QStringLiteral("inner.txt"), QStringLiteral("y\n")));
    QVERIFY(writeFile(dir, QStringLiteral("junk.ign"), QStringLiteral("z\n")));

    GitService git(dir);
    CleanupDialog dialog(&git);

    auto *tree = dialog.findChild<QTreeWidget *>(QStringLiteral("cleanTree"));
    QVERIFY(tree);
    QCOMPARE(tree->topLevelItemCount(), 3);

    const QTreeWidgetItem *untrackedFiles = tree->topLevelItem(0);
    const QTreeWidgetItem *untrackedDirs = tree->topLevelItem(1);
    const QTreeWidgetItem *ignored = tree->topLevelItem(2);
    QCOMPARE(untrackedFiles->text(0), QStringLiteral("Untracked files"));
    QCOMPARE(untrackedDirs->text(0), QStringLiteral("Untracked directories"));
    QCOMPARE(ignored->text(0), QStringLiteral("Ignored files"));
    QCOMPARE(untrackedFiles->childCount(), 1);
    QCOMPARE(untrackedFiles->child(0)->text(0), QStringLiteral("untracked.txt"));
    QCOMPARE(untrackedDirs->childCount(), 1);
    QCOMPARE(untrackedDirs->child(0)->text(0), QStringLiteral("untracked_dir/"));
    QCOMPARE(ignored->childCount(), 1);
    QCOMPARE(ignored->child(0)->text(0), QStringLiteral("junk.ign"));
    QCOMPARE(untrackedFiles->child(0)->checkState(0), Qt::Checked);

    auto *statusLabel = dialog.findChild<QLabel *>(QStringLiteral("statusLabel"));
    QVERIFY(statusLabel);
    QVERIFY(statusLabel->text().contains(QStringLiteral("3")));
}

void tst_Dialogs2::resolveDialogMarkResolved()
{
    const QString dir = makeRepoWithConflict();
    requireRepo(dir);
    GitService git(dir);

    ResolveDialog dialog(&git);
    auto *table = dialog.findChild<QTableWidget *>(QStringLiteral("conflictsTable"));
    QVERIFY(table);
    QCOMPARE(table->rowCount(), 1);
    QCOMPARE(table->item(0, 0)->text(), QStringLiteral("file.txt"));

    auto *stageButton = dialog.findChild<QPushButton *>(QStringLiteral("stageButton"));
    auto *unstageButton = dialog.findChild<QPushButton *>(QStringLiteral("unstageButton"));
    auto *resolveButton = dialog.findChild<QPushButton *>(QStringLiteral("resolveButton"));
    auto *mergetoolButton = dialog.findChild<QPushButton *>(QStringLiteral("mergetoolButton"));
    auto *tortoisemergeButton = dialog.findChild<QPushButton *>(QStringLiteral("tortoisemergeButton"));
    auto *abortButton = dialog.findChild<QPushButton *>(QStringLiteral("abortButton"));
    QVERIFY(stageButton && unstageButton && resolveButton && mergetoolButton && tortoisemergeButton && abortButton);
    QVERIFY(stageButton->isEnabled());
    QVERIFY(tortoisemergeButton->isEnabled());
    QVERIFY(abortButton->isEnabled());   // a merge is in progress

    // "mark resolved" stages the path: the conflict disappears
    resolveButton->click();
    QCOMPARE(table->rowCount(), 0);
    QVERIFY(!stageButton->isEnabled());  // nothing left to act on

    bool ok = false;
    QVERIFY(git.unmergedFiles(&ok).isEmpty());
    QVERIFY(ok);
}

void tst_Dialogs2::tagManagerDialog()
{
    const QString dir = makeRepo();
    requireRepo(dir);
    GitService git(dir);
    QVERIFY(git.createTag(QStringLiteral("v1.0")).ok());

    TagManagerDialog dialog(&git);
    auto *tagTable = dialog.findChild<QTableWidget *>(QStringLiteral("tagTable"));
    QVERIFY(tagTable);
    QCOMPARE(tagTable->rowCount(), 1);
    QCOMPARE(tagTable->item(0, 0)->text(), QStringLiteral("v1.0"));
    QCOMPARE(tagTable->item(0, 2)->text(), QStringLiteral("Lightweight"));

    auto *nameEdit = dialog.findChild<QLineEdit *>(QStringLiteral("nameEdit"));
    auto *messageEdit = dialog.findChild<QPlainTextEdit *>(QStringLiteral("messageEdit"));
    auto *annotatedCheck = dialog.findChild<QCheckBox *>(QStringLiteral("annotatedCheck"));
    QVERIFY(nameEdit && messageEdit && annotatedCheck);
    QVERIFY(!messageEdit->isEnabled());   // only annotated tags take a message

    // create an annotated tag through the dialog
    nameEdit->setText(QStringLiteral("v2.0"));
    annotatedCheck->setChecked(true);
    QVERIFY(messageEdit->isEnabled());
    messageEdit->setPlainText(QStringLiteral("Second release"));
    dialog.findChild<QPushButton *>(QStringLiteral("createButton"))->click();

    QCOMPARE(tagTable->rowCount(), 2);
    bool ok = false;
    const QList<GitService::TagInfo> tags = git.tags(&ok);
    QVERIFY(ok);
    QCOMPARE(tags.size(), 2);
    QVERIFY(tags.at(1).annotated);   // sorted: v1.0, v2.0
    QCOMPARE(tags.at(1).subject, QStringLiteral("Second release"));

    auto *statusLabel = dialog.findChild<QLabel *>(QStringLiteral("statusLabel"));
    QVERIFY(statusLabel);
    QVERIFY(statusLabel->text().contains(QStringLiteral("v2.0")));
}

void tst_Dialogs2::stashManagerDialog()
{
    const QString dir = makeRepoWithBranches();   // one modification to stash
    requireRepo(dir);
    GitService git(dir);

    StashManagerDialog dialog(&git);
    auto *stashTable = dialog.findChild<QTableWidget *>(QStringLiteral("stashTable"));
    QVERIFY(stashTable);
    QCOMPARE(stashTable->rowCount(), 0);
    QVERIFY(!dialog.findChild<QPushButton *>(QStringLiteral("applyButton"))->isEnabled());

    QVERIFY(writeFile(dir, QStringLiteral("new.txt"), QStringLiteral("untracked\n")));
    dialog.findChild<QLineEdit *>(QStringLiteral("messageEdit"))->setText(QStringLiteral("my stash"));
    dialog.findChild<QCheckBox *>(QStringLiteral("includeUntrackedCheck"))->setChecked(true);
    dialog.findChild<QPushButton *>(QStringLiteral("saveButton"))->click();

    QCOMPARE(stashTable->rowCount(), 1);
    QCOMPARE(stashTable->item(0, 1)->text(), QStringLiteral("main"));
    QVERIFY(stashTable->item(0, 2)->text().contains(QStringLiteral("my stash")));
    QVERIFY(!QFileInfo::exists(dir + QStringLiteral("/new.txt")));   // untracked included

    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("applyButton"))->isEnabled());
    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("popButton"))->isEnabled());
    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("dropButton"))->isEnabled());
}

void tst_Dialogs2::stashManagerKeepIndex()
{
    // End-to-end pass-through of the keep-index checkbox (a README hygiene
    // item): the Stash manager must forward --keep-index so the staged
    // content survives the stash in index AND work tree.
    const QString dir = makeRepoWithBranches();
    requireRepo(dir);
    GitService git(dir);

    // stage the current modification, then add an unstaged delta on top
    QVERIFY(gitRun(dir, {QStringLiteral("add"), QStringLiteral("file.txt")}));
    QVERIFY(writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\nmodified\nworktree\n")));

    StashManagerDialog dialog(&git);
    dialog.findChild<QLineEdit *>(QStringLiteral("messageEdit"))->setText(QStringLiteral("keep"));
    auto *keepIndexCheck = dialog.findChild<QCheckBox *>(QStringLiteral("keepIndexCheck"));
    QVERIFY(keepIndexCheck);
    QVERIFY(!keepIndexCheck->isChecked());
    keepIndexCheck->setChecked(true);
    dialog.findChild<QPushButton *>(QStringLiteral("saveButton"))->click();

    auto *stashTable = dialog.findChild<QTableWidget *>(QStringLiteral("stashTable"));
    QVERIFY(stashTable);
    QCOMPARE(stashTable->rowCount(), 1);
    QVERIFY(stashTable->item(0, 2)->text().contains(QStringLiteral("keep")));

    // the staged content is intact in the work tree file ...
    QFile staged(QDir(dir).filePath(QStringLiteral("file.txt")));
    QVERIFY(staged.open(QIODevice::ReadOnly));
    const QString content = QString::fromUtf8(staged.readAll());
    staged.close();
    QCOMPARE(content, QStringLiteral("initial\nmodified\n"));

    // ... and still staged (no work-tree changes on top)
    bool ok = false;
    const QList<GitService::StatusEntry> status = git.status(&ok);
    QVERIFY(ok);
    QCOMPARE(status.size(), 1);
    QVERIFY(status.at(0).staged());
    QVERIFY(!status.at(0).hasWorktreeChanges());
}

void tst_Dialogs2::renameDialog()
{
    const QString dir = makeRepo();
    requireRepo(dir);
    GitService git(dir);

    RenameDialog dialog(&git, QStringLiteral("file.txt"), QStringLiteral("renamed.txt"));
    auto *fromEdit = dialog.findChild<QLineEdit *>(QStringLiteral("fromEdit"));
    auto *toEdit = dialog.findChild<QLineEdit *>(QStringLiteral("toEdit"));
    QVERIFY(fromEdit && toEdit);
    QCOMPARE(fromEdit->text(), QStringLiteral("file.txt"));
    QCOMPARE(toEdit->text(), QStringLiteral("renamed.txt"));

    // git mv through the dialog (synchronous, no confirmation modal)
    dialog.findChild<QPushButton *>(QStringLiteral("renameButton"))->click();
    QVERIFY(!QFileInfo::exists(dir + QStringLiteral("/file.txt")));
    QVERIFY(QFileInfo::exists(dir + QStringLiteral("/renamed.txt")));

    auto *statusLabel = dialog.findChild<QLabel *>(QStringLiteral("statusLabel"));
    QVERIFY(statusLabel);
    QVERIFY(statusLabel->text().contains(QStringLiteral("Renamed")));
}

void tst_Dialogs2::ignoreDialog()
{
    const QString dir = makeRepo();
    requireRepo(dir);
    QVERIFY(writeFile(dir, QStringLiteral("junk.o"), QStringLiteral("x\n")));
    QVERIFY(writeFile(dir, QStringLiteral("keep.c"), QStringLiteral("y\n")));
    GitService git(dir);

    IgnoreDialog dialog(&git, QStringLiteral("*.o"));
    auto *patternEdit = dialog.findChild<QLineEdit *>(QStringLiteral("patternEdit"));
    QVERIFY(patternEdit);
    QCOMPARE(patternEdit->text(), QStringLiteral("*.o"));

    // the preview lists the matching untracked paths
    auto *previewList = dialog.findChild<QListWidget *>(QStringLiteral("previewList"));
    QVERIFY(previewList);
    QCOMPARE(previewList->count(), 1);
    QCOMPARE(previewList->item(0)->text(), QStringLiteral("junk.o"));

    QVERIFY(dialog.findChild<QRadioButton *>(QStringLiteral("repoRadio"))->isChecked());
    QVERIFY(!dialog.findChild<QRadioButton *>(QStringLiteral("localRadio"))->isChecked());
    QVERIFY(dialog.repoTargetSelected());

    // write the pattern through the dialog
    dialog.findChild<QPushButton *>(QStringLiteral("ignoreButton"))->click();
    QFile gitignore(dir + QStringLiteral("/.gitignore"));
    QVERIFY(gitignore.open(QIODevice::ReadOnly | QIODevice::Text));
    QVERIFY(QString::fromUtf8(gitignore.readAll()).contains(QStringLiteral("*.o")));
    gitignore.close();

    auto *statusLabel = dialog.findChild<QLabel *>(QStringLiteral("statusLabel"));
    QVERIFY(statusLabel);
    QVERIFY(statusLabel->text().contains(QStringLiteral(".gitignore")));

    // local target writes to .git/info/exclude instead
    IgnoreDialog localDialog(&git, QStringLiteral("*.c"));
    localDialog.findChild<QRadioButton *>(QStringLiteral("localRadio"))->setChecked(true);
    QVERIFY(!localDialog.repoTargetSelected());
    localDialog.findChild<QPushButton *>(QStringLiteral("ignoreButton"))->click();
    QFile exclude(dir + QStringLiteral("/.git/info/exclude"));
    QVERIFY(exclude.open(QIODevice::ReadOnly | QIODevice::Text));
    QVERIFY(QString::fromUtf8(exclude.readAll()).contains(QStringLiteral("*.c")));
    exclude.close();
}

void tst_Dialogs2::exportDialog()
{
    const QString dir = makeRepo();
    requireRepo(dir);
    GitService git(dir);

    ExportDialog dialog(&git);
    auto *revEdit = dialog.findChild<QLineEdit *>(QStringLiteral("revEdit"));
    QVERIFY(revEdit);
    QCOMPARE(revEdit->text(), QStringLiteral("HEAD"));

    auto *formatCombo = dialog.findChild<QComboBox *>(QStringLiteral("formatCombo"));
    QVERIFY(formatCombo);
    QCOMPARE(formatCombo->count(), 3);   // tar, zip, directory

    const QString target = m_temp->filePath(QStringLiteral("export.tar"));
    dialog.findChild<QLineEdit *>(QStringLiteral("targetEdit"))->setText(target);
    dialog.findChild<QPushButton *>(QStringLiteral("exportButton"))->click();

    QVERIFY(QFileInfo::exists(target));
    QFile tarFile(target);
    QVERIFY(tarFile.open(QIODevice::ReadOnly));
    QVERIFY(tarFile.seek(257));
    QCOMPARE(tarFile.read(5), QByteArray("ustar"));
    tarFile.close();

    auto *statusLabel = dialog.findChild<QLabel *>(QStringLiteral("statusLabel"));
    QVERIFY(statusLabel);
    QVERIFY(statusLabel->text().contains(QStringLiteral("Exported")));
}

void tst_Dialogs2::settingsExternalToolsTab()
{
    const QString dir = makeRepo();
    requireRepo(dir);
    GitService git(dir);

    // direct round-trip through the dialog's public save + refresh
    {
        SettingsDialog dialog(&git);
        auto *tabs = dialog.findChild<QTabWidget *>(QStringLiteral("tabs"));
        QVERIFY(tabs);
        QCOMPARE(tabs->count(), 4);   // General, External tools, Hooks, Advanced
        QCOMPARE(tabs->tabText(1), QStringLiteral("External tools"));
        QCOMPARE(tabs->tabText(2), QStringLiteral("Hooks"));   // Wave C

        dialog.findChild<QLineEdit *>(QStringLiteral("diffToolEdit"))->setText(QStringLiteral("meld"));
        dialog.findChild<QLineEdit *>(QStringLiteral("difftoolCmdEdit"))
            ->setText(QStringLiteral("meld \"$LOCAL\" \"$REMOTE\""));
        dialog.findChild<QLineEdit *>(QStringLiteral("mergeToolEdit"))->setText(QStringLiteral("tgit-test"));
        dialog.findChild<QLineEdit *>(QStringLiteral("mergetoolCmdEdit"))
            ->setText(QStringLiteral("custom \"$BASE\" \"$LOCAL\" \"$REMOTE\" \"$MERGED\""));
        dialog.findChild<QCheckBox *>(QStringLiteral("keepBackupCheck"))->setChecked(false);

        dialog.saveExternalTools();

        bool found = false;
        QCOMPARE(git.configGet(QStringLiteral("diff.tool"), &found), QStringLiteral("meld"));
        QVERIFY(found);
        QCOMPARE(git.configGet(QStringLiteral("difftool.meld.cmd")),
                 QStringLiteral("meld \"$LOCAL\" \"$REMOTE\""));
        QCOMPARE(git.configGet(QStringLiteral("merge.tool"), &found), QStringLiteral("tgit-test"));
        QVERIFY(found);
        QCOMPARE(git.configGet(QStringLiteral("mergetool.tgit-test.cmd")),
                 QStringLiteral("custom \"$BASE\" \"$LOCAL\" \"$REMOTE\" \"$MERGED\""));
        QCOMPARE(git.configGet(QStringLiteral("mergetool.keepBackup")), QStringLiteral("false"));
    }

    // a fresh dialog reads the values back through git config
    {
        SettingsDialog dialog(&git);
        QCOMPARE(dialog.findChild<QLineEdit *>(QStringLiteral("diffToolEdit"))->text(), QStringLiteral("meld"));
        QCOMPARE(dialog.findChild<QLineEdit *>(QStringLiteral("difftoolCmdEdit"))->text(),
                 QStringLiteral("meld \"$LOCAL\" \"$REMOTE\""));
        QCOMPARE(dialog.findChild<QLineEdit *>(QStringLiteral("mergeToolEdit"))->text(), QStringLiteral("tgit-test"));
        QCOMPARE(dialog.findChild<QLineEdit *>(QStringLiteral("mergetoolCmdEdit"))->text(),
                 QStringLiteral("custom \"$BASE\" \"$LOCAL\" \"$REMOTE\" \"$MERGED\""));
        QVERIFY(!dialog.findChild<QCheckBox *>(QStringLiteral("keepBackupCheck"))->isChecked());
    }

    // clearing the tool name drops the selection from the config
    {
        SettingsDialog dialog(&git);
        dialog.findChild<QLineEdit *>(QStringLiteral("diffToolEdit"))->setText(QString());
        dialog.saveExternalTools();
        bool found = true;
        git.configGet(QStringLiteral("diff.tool"), &found);
        QVERIFY(!found);
    }
}

void tst_Dialogs2::logDialogContextMenuActions()
{
    const QString dir = makeRepo();
    requireRepo(dir);
    GitService git(dir);

    LogDialog dialog(&git);
    QVERIFY(dialog.logModel());
    QCOMPARE(dialog.logModel()->rowCount(), 1);
    const QString sha = dialog.logModel()->entry(0).sha;
    QCOMPARE(sha.size(), 40);

    // the context menu's "Copy SHA" action works on the selected revision;
    // row 0 is selected at construction time. (The tag and checkout actions
    // are modal-input driven; the underlying createTag/switchToRevision
    // operations are covered by tst_gitservice.)
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onCopySha", Qt::DirectConnection));
    QCOMPARE(QGuiApplication::clipboard()->text(), sha);
    QVERIFY(dialog.statusLabelText().contains(QStringLiteral("Copied")));
}

QTEST_MAIN(tst_Dialogs2)
#include "tst_dialogs2.moc"
