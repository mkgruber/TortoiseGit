#include <QtTest>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTableView>

#include "gitservice.h"
#include "models/LogModel.h"
#include "models/StatusModel.h"
#include "version.h"
#include "dialogs/AboutDialog.h"
#include "dialogs/CommitDialog.h"
#include "dialogs/LogDialog.h"
#include "dialogs/SettingsDialog.h"
#include "dialogs/SyncDialog.h"

// Smoke tests for the dialogs themselves, run with QT_QPA_PLATFORM=offscreen.
// The logic layers (GitService, models) are covered by their own test suites;
// here we verify that every dialog constructs, loads its data through git and
// wires its widgets under a headless platform plugin.
class tst_Dialogs : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void aboutDialog();
    void commitDialog();
    void logDialog();
    void syncDialog();
    void settingsDialog();

private:
    // Fixture helpers return an empty QString on failure (QVERIFY is not
    // usable in non-void functions); requireRepo() turns that into a failure.
    QString makeRepoWithCommitAndChanges();
    void requireRepo(const QString &dir);
    static bool gitRun(const QString &dir, const QStringList &args);
    static bool writeFile(const QString &dir, const QString &name, const QString &content);

    std::unique_ptr<QTemporaryDir> m_temp;
};

void tst_Dialogs::init()
{
    m_temp = std::make_unique<QTemporaryDir>();
    QVERIFY(m_temp->isValid());
}

void tst_Dialogs::cleanup()
{
    m_temp.reset();
}

bool tst_Dialogs::gitRun(const QString &dir, const QStringList &args)
{
    return GitService::runIn(dir, args).ok();
}

bool tst_Dialogs::writeFile(const QString &dir, const QString &name, const QString &content)
{
    QFile file(QDir(dir).filePath(name));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    file.write(content.toUtf8());
    return true;
}

QString tst_Dialogs::makeRepoWithCommitAndChanges()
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
    if (!gitRun(dir, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"),
                      m_temp->filePath(QStringLiteral("remote.git"))}))
        return QString();
    if (!writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\n")))
        return QString();
    if (!gitRun(dir, {QStringLiteral("add"), QStringLiteral("file.txt")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("Initial commit")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\nmodified\n")))
        return QString();
    return dir;
}

void tst_Dialogs::requireRepo(const QString &dir)
{
    QVERIFY2(!dir.isEmpty(), "fixture repository could not be created");
}

void tst_Dialogs::aboutDialog()
{
    AboutDialog dialog;
    QCOMPARE(dialog.windowTitle(), QStringLiteral("About TortoiseGit"));

    const auto *title = dialog.findChild<QLabel *>(QStringLiteral("titleLabel"));
    QVERIFY(title);
    QCOMPARE(title->text(), QStringLiteral("TortoiseGit"));

    const auto *version = dialog.findChild<QLabel *>(QStringLiteral("versionLabel"));
    QVERIFY(version);
    QVERIFY(version->text().contains(QLatin1String(TORTOISEGIT_VERSION)));
    QVERIFY(version->text().contains(QStringLiteral("tortoisegit")));
}

void tst_Dialogs::commitDialog()
{
    const QString dir = makeRepoWithCommitAndChanges();
    requireRepo(dir);
    GitService git(dir);

    CommitDialog dialog(&git);
    QVERIFY(dialog.statusModel());
    QCOMPARE(dialog.statusModel()->rowCount(), 1);
    QCOMPARE(dialog.statusModel()->entry(0).path, QStringLiteral("file.txt"));

    auto *fileTable = dialog.findChild<QTableView *>(QStringLiteral("fileTable"));
    QVERIFY(fileTable);
    QVERIFY(fileTable->model() == dialog.statusModel());

    auto *diffView = dialog.findChild<QPlainTextEdit *>(QStringLiteral("diffView"));
    QVERIFY(diffView);

    // The diff of the selected (only) row is loaded at construction time.
    QVERIFY(diffView->toPlainText().contains(QStringLiteral("modified")));

    auto *amend = dialog.findChild<QCheckBox *>(QStringLiteral("amendCheck"));
    QVERIFY(amend);
    QVERIFY(amend->isEnabled()); // HEAD exists

    auto *commitButton = dialog.findChild<QPushButton *>(QStringLiteral("commitButton"));
    QVERIFY(commitButton);
    auto *messageEdit = dialog.findChild<QPlainTextEdit *>(QStringLiteral("messageEdit"));
    QVERIFY(messageEdit);

    // Commit button follows the message editor.
    messageEdit->setPlainText(QStringLiteral("  "));
    QVERIFY(!commitButton->isEnabled());
    messageEdit->setPlainText(QStringLiteral("A real message"));
    QVERIFY(commitButton->isEnabled());
}

void tst_Dialogs::logDialog()
{
    const QString dir = makeRepoWithCommitAndChanges();
    requireRepo(dir);
    GitService git(dir);

    LogDialog dialog(&git);
    QVERIFY(dialog.logModel());
    QCOMPARE(dialog.logModel()->rowCount(), 1);
    QCOMPARE(dialog.logModel()->entry(0).subject, QStringLiteral("Initial commit"));

    QVERIFY(dialog.findChild<QTableView *>(QStringLiteral("logTable")));
    QVERIFY(dialog.findChild<QPlainTextEdit *>(QStringLiteral("messageView")));
    QVERIFY(dialog.findChild<QTableWidget *>(QStringLiteral("changesTable")));
    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("loadMoreButton")));
    QVERIFY(dialog.findChild<QLabel *>(QStringLiteral("statusLabel")));
}

void tst_Dialogs::syncDialog()
{
    const QString dir = makeRepoWithCommitAndChanges();
    requireRepo(dir);
    GitService git(dir);

    SyncDialog dialog(&git);

    auto *remoteCombo = dialog.findChild<QComboBox *>(QStringLiteral("remoteCombo"));
    QVERIFY(remoteCombo);
    QCOMPARE(remoteCombo->count(), 1);
    QCOMPARE(remoteCombo->currentText(), QStringLiteral("origin"));

    const auto *branchLabel = dialog.findChild<QLabel *>(QStringLiteral("branchLabel"));
    QVERIFY(branchLabel);
    QVERIFY(branchLabel->text().contains(QStringLiteral("main")));

    QVERIFY(dialog.findChild<QPlainTextEdit *>(QStringLiteral("outputView")));
    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("fetchButton")));
    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("pullButton")));
    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("pushButton")));
    QVERIFY(dialog.findChild<QLabel *>(QStringLiteral("statusLabel")));
}

void tst_Dialogs::settingsDialog()
{
    const QString dir = makeRepoWithCommitAndChanges();
    requireRepo(dir);
    GitService git(dir);

    SettingsDialog dialog(&git);

    auto *nameEdit = dialog.findChild<QLineEdit *>(QStringLiteral("userNameEdit"));
    QVERIFY(nameEdit);
    QCOMPARE(nameEdit->text(), QStringLiteral("Test User"));

    auto *emailEdit = dialog.findChild<QLineEdit *>(QStringLiteral("userEmailEdit"));
    QVERIFY(emailEdit);
    QCOMPARE(emailEdit->text(), QStringLiteral("test@example.com"));

    auto *configTable = dialog.findChild<QTableWidget *>(QStringLiteral("configTable"));
    QVERIFY(configTable);
    QVERIFY(configTable->rowCount() >= 4);

    // the filter hides non-matching rows
    auto *searchEdit = dialog.findChild<QLineEdit *>(QStringLiteral("searchEdit"));
    QVERIFY(searchEdit);
    searchEdit->setText(QStringLiteral("user.name"));
    for (int row = 0; row < configTable->rowCount(); ++row) {
        if (configTable->item(row, 0) && configTable->item(row, 0)->text() == QStringLiteral("user.name"))
            QVERIFY(!configTable->isRowHidden(row));
        else
            QVERIFY(configTable->isRowHidden(row));
    }
    searchEdit->setText(QString());
    QVERIFY(!configTable->isRowHidden(0));
}

QTEST_MAIN(tst_Dialogs)
#include "tst_dialogs.moc"
