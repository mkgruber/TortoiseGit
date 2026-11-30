#include <QtTest>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "gitservice.h"
#include "models/LogModel.h"
#include "models/StatusModel.h"

class tst_Models : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void statusModelCounts();
    void statusModelData();
    void statusModelStagedToggle();
    void logModelReload();
    void logModelLoadMore();

private:
    // Fixture helpers return an empty QString on failure (QVERIFY is not
    // usable in non-void functions); requireRepo() turns that into a failure.
    QString makeRepoWithChanges();   // base commit + one modified + one untracked file
    QString makeRepoWithCommits(int count);
    void requireRepo(const QString &dir);
    static bool gitRun(const QString &dir, const QStringList &args);
    static bool writeFile(const QString &dir, const QString &name, const QString &content);

    std::unique_ptr<QTemporaryDir> m_temp;
};

void tst_Models::init()
{
    m_temp = std::make_unique<QTemporaryDir>();
    QVERIFY(m_temp->isValid());
}

void tst_Models::cleanup()
{
    m_temp.reset();
}

bool tst_Models::gitRun(const QString &dir, const QStringList &args)
{
    return GitService::runIn(dir, args).ok();
}

bool tst_Models::writeFile(const QString &dir, const QString &name, const QString &content)
{
    QFile file(QDir(dir).filePath(name));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    file.write(content.toUtf8());
    return true;
}

QString tst_Models::makeRepoWithChanges()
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
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("Initial")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("file.txt"), QStringLiteral("initial\nmodified\n")))
        return QString();
    if (!writeFile(dir, QStringLiteral("untracked.txt"), QStringLiteral("new\n")))
        return QString();
    return dir;
}

QString tst_Models::makeRepoWithCommits(int count)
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
    for (int i = 1; i <= count; ++i) {
        if (!writeFile(dir, QStringLiteral("f%1.txt").arg(i), QStringLiteral("v%1\n").arg(i)))
            return QString();
        if (!gitRun(dir, {QStringLiteral("add"), QStringLiteral(".")}))
            return QString();
        if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("commit %1").arg(i)}))
            return QString();
    }
    return dir;
}

void tst_Models::requireRepo(const QString &dir)
{
    QVERIFY2(!dir.isEmpty(), "fixture repository could not be created");
}

void tst_Models::statusModelCounts()
{
    const QString dir = makeRepoWithChanges();
    requireRepo(dir);
    GitService git(dir);
    StatusModel model(&git);
    QCOMPARE(model.rowCount(), 0);

    QVERIFY(model.refresh());
    QCOMPARE(model.rowCount(), 2);
    QCOMPARE(model.columnCount(), 3);
    QCOMPARE(model.stagedCount(), 0);
    QVERIFY(model.errorString().isEmpty());

    // header data
    QCOMPARE(model.headerData(0, Qt::Horizontal), QStringLiteral("Staged"));
    QCOMPARE(model.headerData(1, Qt::Horizontal), QStringLiteral("X/Y"));
    QCOMPARE(model.headerData(2, Qt::Horizontal), QStringLiteral("Path"));
}

void tst_Models::statusModelData()
{
    const QString dir = makeRepoWithChanges();
    requireRepo(dir);
    GitService git(dir);
    StatusModel model(&git);
    QVERIFY(model.refresh());

    int modifiedRow = -1;
    int untrackedRow = -1;
    for (int row = 0; row < model.rowCount(); ++row) {
        if (model.entry(row).path == QStringLiteral("file.txt"))
            modifiedRow = row;
        if (model.entry(row).path == QStringLiteral("untracked.txt"))
            untrackedRow = row;
    }
    QVERIFY(modifiedRow >= 0);
    QVERIFY(untrackedRow >= 0);

    const QModelIndex statusIndex = model.index(modifiedRow, StatusModel::ColStatus);
    QCOMPARE(model.data(statusIndex, Qt::DisplayRole).toString(), QStringLiteral(" M"));

    const QModelIndex pathIndex = model.index(modifiedRow, StatusModel::ColPath);
    QCOMPARE(model.data(pathIndex, Qt::DisplayRole).toString(), QStringLiteral("file.txt"));

    const QModelIndex stagedIndex = model.index(modifiedRow, StatusModel::ColStaged);
    QCOMPARE(model.data(stagedIndex, Qt::CheckStateRole), Qt::Unchecked);
    QCOMPARE(model.flags(stagedIndex) & Qt::ItemIsUserCheckable, Qt::ItemIsUserCheckable);
    // the plain path column is not checkable
    QCOMPARE(model.flags(pathIndex) & Qt::ItemIsUserCheckable, Qt::ItemFlags{});

    const QModelIndex untrackedStaged = model.index(untrackedRow, StatusModel::ColStaged);
    QCOMPARE(model.data(untrackedStaged, Qt::DisplayRole).toString(), QStringLiteral("Untracked"));
}

void tst_Models::statusModelStagedToggle()
{
    const QString dir = makeRepoWithChanges();
    requireRepo(dir);
    GitService git(dir);
    StatusModel model(&git);
    QVERIFY(model.refresh());

    int modifiedRow = -1;
    for (int row = 0; row < model.rowCount(); ++row) {
        if (model.entry(row).path == QStringLiteral("file.txt"))
            modifiedRow = row;
    }
    QVERIFY(modifiedRow >= 0);

    // stage the file through the model
    const QModelIndex stagedIndex = model.index(modifiedRow, StatusModel::ColStaged);
    QVERIFY(model.setData(stagedIndex, Qt::Checked, Qt::CheckStateRole));

    bool ok = false;
    QList<GitService::StatusEntry> entries = git.status(&ok);
    QVERIFY(ok);
    QCOMPARE(entries.size(), 2);
    QCOMPARE(entries.at(0).x, QChar(u'M'));
    QVERIFY(entries.at(0).staged());

    model.refresh();
    QCOMPARE(model.stagedCount(), 1);

    // and back: unstage
    const QModelIndex newStagedIndex = model.index(0, StatusModel::ColStaged);
    QVERIFY(model.entry(0).staged());
    QVERIFY(model.setData(newStagedIndex, Qt::Unchecked, Qt::CheckStateRole));

    entries = git.status(&ok);
    QVERIFY(ok);
    QCOMPARE(entries.at(0).x, QChar(u' '));
    QCOMPARE(entries.at(0).y, QChar(u'M'));

    // setData on a non-staged column or with a wrong role is rejected
    QVERIFY(!model.setData(model.index(0, StatusModel::ColPath), Qt::Checked, Qt::CheckStateRole));
    QVERIFY(!model.setData(model.index(0, StatusModel::ColStaged), QStringLiteral("text"), Qt::EditRole));
}

void tst_Models::logModelReload()
{
    const QString dir = makeRepoWithCommits(3);
    requireRepo(dir);
    GitService git(dir);
    LogModel model(&git);
    QCOMPARE(model.rowCount(), 0);

    QVERIFY(model.reload());
    QCOMPARE(model.rowCount(), 3);
    QCOMPARE(model.columnCount(), 6);
    QVERIFY(model.errorString().isEmpty());

    const GitService::LogEntry newest = model.entry(0);
    QCOMPARE(newest.subject, QStringLiteral("commit 3"));
    QCOMPARE(newest.sha.size(), 40);

    QCOMPARE(model.headerData(0, Qt::Horizontal), QStringLiteral("Graph"));
    QCOMPARE(model.headerData(1, Qt::Horizontal), QStringLiteral("SHA"));
    QCOMPARE(model.headerData(5, Qt::Horizontal), QStringLiteral("Message"));

    const QModelIndex shaIndex = model.index(0, LogModel::ColSha);
    QCOMPARE(model.data(shaIndex, Qt::DisplayRole).toString().size(), 8); // abbreviated
    QCOMPARE(model.data(shaIndex, Qt::ToolTipRole).toString(), newest.sha);

    const QModelIndex graphIndex = model.index(0, LogModel::ColGraph);
    QVERIFY(!model.data(graphIndex, Qt::DisplayRole).toString().isEmpty());

    const QModelIndex msgIndex = model.index(0, LogModel::ColMessage);
    QCOMPARE(model.data(msgIndex, Qt::DisplayRole).toString(), QStringLiteral("commit 3"));

    const QModelIndex refsIndex = model.index(0, LogModel::ColRefs);
    QVERIFY(model.data(refsIndex, Qt::DisplayRole).toString().contains(QStringLiteral("main")));
}

void tst_Models::logModelLoadMore()
{
    const QString dir = makeRepoWithCommits(6);
    requireRepo(dir);
    GitService git(dir);
    LogModel model(&git);
    model.setPageSize(4);

    QVERIFY(model.reload());
    QCOMPARE(model.rowCount(), 4);

    QVERIFY(model.loadMore());
    QCOMPARE(model.rowCount(), 6);
    QCOMPARE(model.entry(4).subject, QStringLiteral("commit 2"));
    QCOMPARE(model.entry(5).subject, QStringLiteral("commit 1"));

    // nothing more to load
    QVERIFY(!model.loadMore());
    QVERIFY(model.errorString().isEmpty());
    QCOMPARE(model.rowCount(), 6);

    // entries out of range are handled gracefully
    QVERIFY(model.entry(99).sha.isEmpty());
}

QTEST_GUILESS_MAIN(tst_Models)
#include "tst_models.moc"
