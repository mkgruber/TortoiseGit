#include <QtTest>
#include <QColor>
#include <QDir>
#include <QTemporaryDir>

#include "gitservice.h"
#include "models/GraphModel.h"

// Revision graph model: the lane layout is tested both on injected synthetic
// topological orders (exact lane/edge expectations, no git involved) and on
// fixture repositories through the real `git log --all --topo-order` load
// path (linear, branch/merge, octopus merge, orphan root, reload stability).
class tst_GraphModel : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void injectedLinearChain();
    void injectedBranchMerge();
    void injectedOctopusMerge();
    void injectedOrphanChains();
    void injectedOffWindowParent();
    void injectedFirstParentEmphasis();
    void laneColorIsStable();

    void fixtureLinearRepo();
    void fixtureBranchMergeRepo();
    void fixtureOctopusRepo();
    void fixtureOrphanRootRepo();
    void fixtureEmptyRepo();
    void fixtureLaneStabilityAcrossReloads();
    void tableModelRoles();

private:
    static GitService::GraphCommit commit(const QString &sha, const QStringList &parents,
                                           const QString &subject);
    QString makeLinearRepo(int commits);
    QString makeBranchMergeRepo();
    QString makeOctopusRepo();
    QString makeOrphanRepo();
    static bool gitRun(const QString &dir, const QStringList &args);
    static bool writeFile(const QString &dir, const QString &name, const QString &content);
    static QString shaOf(const QString &dir, const QString &subject);
    static QString edgeDump(const GraphModel *model);

    std::unique_ptr<QTemporaryDir> m_temp;
};

void tst_GraphModel::init()
{
    m_temp = std::make_unique<QTemporaryDir>();
    QVERIFY(m_temp->isValid());
}

void tst_GraphModel::cleanup()
{
    m_temp.reset();
}

GitService::GraphCommit tst_GraphModel::commit(const QString &sha, const QStringList &parents,
                                               const QString &subject)
{
    GitService::GraphCommit c;
    c.sha = sha;
    c.parents = parents;
    c.subject = subject;
    c.author = QStringLiteral("Test User");
    c.date = QStringLiteral("2026-01-01 00:00:00 +0000");
    return c;
}

bool tst_GraphModel::gitRun(const QString &dir, const QStringList &args)
{
    return GitService::runIn(dir, args).ok();
}

bool tst_GraphModel::writeFile(const QString &dir, const QString &name, const QString &content)
{
    QFile file(QDir(dir).filePath(name));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    file.write(content.toUtf8());
    return true;
}

QString tst_GraphModel::shaOf(const QString &dir, const QString &subject)
{
    const GitService::Result r = GitService::runIn(
        dir, {QStringLiteral("log"), QStringLiteral("--all"),
              QStringLiteral("--grep"), QStringLiteral("^%1$").arg(subject),
              QStringLiteral("--pretty=format:%H")});
    return r.ok() ? r.stdOut.trimmed() : QString();
}

QString tst_GraphModel::edgeDump(const GraphModel *model)
{
    QString dump;
    for (int row = 0; row < model->rowCount(); ++row)
        dump += QString::number(model->commitLane(row)) + QLatin1Char('|');
    dump += QLatin1Char('#');
    const QList<GraphModel::Edge> edges = model->edges();
    for (const GraphModel::Edge &e : edges) {
        dump += QStringLiteral("%1,%2->%3,%4,%5;")
                    .arg(e.fromRow).arg(e.fromLane).arg(e.toRow).arg(e.toLane)
                    .arg(e.firstParent ? 1 : 0);
    }
    return dump;
}

// ---- injected (headless, exact expectations) --------------------------------

void tst_GraphModel::injectedLinearChain()
{
    GraphModel model;
    model.setCommits({commit(QStringLiteral("c1"), {QStringLiteral("c2")}, QStringLiteral("C")),
                      commit(QStringLiteral("c2"), {QStringLiteral("c3")}, QStringLiteral("B")),
                      commit(QStringLiteral("c3"), {}, QStringLiteral("A"))});

    QCOMPARE(model.rowCount(), 3);
    QCOMPARE(model.laneCount(), 1);
    QCOMPARE(model.commitLane(0), 0);
    QCOMPARE(model.commitLane(1), 0);
    QCOMPARE(model.commitLane(2), 0);

    const QList<GraphModel::Edge> edges = model.edges();
    QCOMPARE(edges.size(), 2);
    QCOMPARE(edges.at(0), (GraphModel::Edge{0, 0, 1, 0, true}));
    QCOMPARE(edges.at(1), (GraphModel::Edge{1, 0, 2, 0, true}));
}

void tst_GraphModel::injectedBranchMerge()
{
    GraphModel model;
    model.setCommits({commit(QStringLiteral("m"), {QStringLiteral("c"), QStringLiteral("f")}, QStringLiteral("M")),
                      commit(QStringLiteral("c"), {QStringLiteral("b")}, QStringLiteral("C")),
                      commit(QStringLiteral("f"), {QStringLiteral("b")}, QStringLiteral("F")),
                      commit(QStringLiteral("b"), {QStringLiteral("a")}, QStringLiteral("B")),
                      commit(QStringLiteral("a"), {}, QStringLiteral("A"))});

    QCOMPARE(model.rowCount(), 5);
    QCOMPARE(model.laneCount(), 2);
    QCOMPARE(model.commitLane(0), 0);   // M
    QCOMPARE(model.commitLane(1), 0);   // C (first parent of the merge)
    QCOMPARE(model.commitLane(2), 1);   // F (side branch on its own lane)
    QCOMPARE(model.commitLane(3), 0);   // B
    QCOMPARE(model.commitLane(4), 0);   // A

    const QList<GraphModel::Edge> edges = model.edges();
    QCOMPARE(edges.size(), 5);
    // merge -> first parent (same lane, emphasized)
    QVERIFY(edges.contains(GraphModel::Edge{0, 0, 1, 0, true}));
    // merge -> second parent (fans out to lane 1, not emphasized)
    QVERIFY(edges.contains(GraphModel::Edge{0, 0, 2, 1, false}));
    // both children of B join into B's lane
    QVERIFY(edges.contains(GraphModel::Edge{1, 0, 3, 0, true}));
    QVERIFY(edges.contains(GraphModel::Edge{2, 1, 3, 0, true}));
    QVERIFY(edges.contains(GraphModel::Edge{3, 0, 4, 0, true}));
}

void tst_GraphModel::injectedOctopusMerge()
{
    GraphModel model;
    model.setCommits({commit(QStringLiteral("o"), {QStringLiteral("b1"), QStringLiteral("b2"), QStringLiteral("b3")}, QStringLiteral("O")),
                      commit(QStringLiteral("b1"), {QStringLiteral("a")}, QStringLiteral("B1")),
                      commit(QStringLiteral("b2"), {QStringLiteral("a")}, QStringLiteral("B2")),
                      commit(QStringLiteral("b3"), {QStringLiteral("a")}, QStringLiteral("B3")),
                      commit(QStringLiteral("a"), {}, QStringLiteral("A"))});

    QCOMPARE(model.rowCount(), 5);
    QCOMPARE(model.laneCount(), 3);
    QCOMPARE(model.commitLane(0), 0);   // O
    QCOMPARE(model.commitLane(4), 0);   // A: joins on the lowest lane
    // the three merged branches occupy three distinct lanes
    const QList<int> branchLanes = {model.commitLane(1), model.commitLane(2), model.commitLane(3)};
    QVERIFY(branchLanes.contains(0));
    QVERIFY(branchLanes.contains(1));
    QVERIFY(branchLanes.contains(2));

    const QList<GraphModel::Edge> edges = model.edges();
    QCOMPARE(edges.size(), 6);
    QVERIFY(edges.contains(GraphModel::Edge{0, 0, 1, 0, true}));    // O -> B1 (first parent)
    QVERIFY(edges.contains(GraphModel::Edge{0, 0, 2, 1, false}));   // O -> B2
    QVERIFY(edges.contains(GraphModel::Edge{0, 0, 3, 2, false}));   // O -> B3
    QVERIFY(edges.contains(GraphModel::Edge{1, 0, 4, 0, true}));
    QVERIFY(edges.contains(GraphModel::Edge{2, 1, 4, 0, true}));
    QVERIFY(edges.contains(GraphModel::Edge{3, 2, 4, 0, true}));
}

void tst_GraphModel::injectedOrphanChains()
{
    GraphModel model;
    // Two independent chains (an orphan root X1). Freed lanes are reused
    // lowest-first, so the chains share the compact lane space.
    model.setCommits({commit(QStringLiteral("x2"), {QStringLiteral("x1")}, QStringLiteral("X2")),
                      commit(QStringLiteral("x1"), {}, QStringLiteral("X1")),
                      commit(QStringLiteral("c"), {QStringLiteral("b")}, QStringLiteral("C")),
                      commit(QStringLiteral("b"), {QStringLiteral("a")}, QStringLiteral("B")),
                      commit(QStringLiteral("a"), {}, QStringLiteral("A"))});

    QCOMPARE(model.rowCount(), 5);
    QCOMPARE(model.laneCount(), 1);
    QCOMPARE(model.commitLane(1), 0);   // orphan root X1

    // both roots have no outgoing edges; every other commit exactly one
    const QList<GraphModel::Edge> edges = model.edges();
    QCOMPARE(edges.size(), 3);
    QVERIFY(edges.contains(GraphModel::Edge{0, 0, 1, 0, true}));    // X2 -> X1
    QVERIFY(edges.contains(GraphModel::Edge{2, 0, 3, 0, true}));    // C -> B
    QVERIFY(edges.contains(GraphModel::Edge{3, 0, 4, 0, true}));     // B -> A
}

void tst_GraphModel::injectedOffWindowParent()
{
    GraphModel model;
    // Only C and B are loaded; B's parent A is below the window: the edge
    // keeps toRow == -1 (the view draws it continuing below the rows).
    model.setCommits({commit(QStringLiteral("c"), {QStringLiteral("b")}, QStringLiteral("C")),
                      commit(QStringLiteral("b"), {QStringLiteral("a")}, QStringLiteral("B"))});

    QCOMPARE(model.rowCount(), 2);
    QCOMPARE(model.laneCount(), 1);
    const QList<GraphModel::Edge> edges = model.edges();
    QCOMPARE(edges.size(), 2);
    QVERIFY(edges.contains(GraphModel::Edge{0, 0, 1, 0, true}));
    QVERIFY(edges.contains(GraphModel::Edge{1, 0, -1, 0, true}));
}

void tst_GraphModel::injectedFirstParentEmphasis()
{
    GraphModel model;
    model.setCommits({commit(QStringLiteral("m"), {QStringLiteral("c"), QStringLiteral("f"), QStringLiteral("g")}, QStringLiteral("M")),
                      commit(QStringLiteral("c"), {QStringLiteral("b")}, QStringLiteral("C")),
                      commit(QStringLiteral("f"), {QStringLiteral("b")}, QStringLiteral("F")),
                      commit(QStringLiteral("g"), {QStringLiteral("b")}, QStringLiteral("G")),
                      commit(QStringLiteral("b"), {}, QStringLiteral("B"))});

    // Exactly one first-parent edge per non-root commit; every additional
    // parent adds exactly one non-emphasized edge.
    const QList<GraphModel::Edge> edges = model.edges();
    int firstParentEdges = 0;
    int otherEdges = 0;
    for (const GraphModel::Edge &e : edges) {
        if (e.firstParent)
            ++firstParentEdges;
        else
            ++otherEdges;
    }
    QCOMPARE(firstParentEdges, 4);   // M, C, F, G (B is the root)
    QCOMPARE(otherEdges, 2);        // M -> F, M -> G
}

void tst_GraphModel::laneColorIsStable()
{
    const QColor first = GraphModel::laneColor(0);
    QCOMPARE(GraphModel::laneColor(0), first);
    QVERIFY(GraphModel::laneColor(0) != GraphModel::laneColor(1));
    QVERIFY(GraphModel::laneColor(1) != GraphModel::laneColor(2));
    // the palette is a pure function of the lane index (stable, valid at any
    // index - no wrap-around crash)
    QCOMPARE(GraphModel::laneColor(1000), GraphModel::laneColor(1000));
    QVERIFY(GraphModel::laneColor(100000).isValid());
}

// ---- fixture repositories (real git log load path) ---------------------------

QString tst_GraphModel::makeLinearRepo(int count)
{
    const QString dir = m_temp->filePath(QStringLiteral("linear"));
    if (!QDir().mkpath(dir))
        return QString();
    if (!gitRun(dir, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main")}))
        return QString();
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("Test User")});
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("t@example.com")});
    for (int i = 0; i < count; ++i) {
        if (!writeFile(dir, QStringLiteral("file%1.txt").arg(i), QStringLiteral("content %1\n").arg(i)))
            return QString();
        gitRun(dir, {QStringLiteral("add"), QStringLiteral(".")});
        if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"),
                          QStringLiteral("commit %1").arg(i)}))
            return QString();
    }
    return dir;
}

QString tst_GraphModel::makeBranchMergeRepo()
{
    const QString dir = m_temp->filePath(QStringLiteral("merge"));
    if (!QDir().mkpath(dir))
        return QString();
    if (!gitRun(dir, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main")}))
        return QString();
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("Test User")});
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("t@example.com")});

    if (!writeFile(dir, QStringLiteral("f.txt"), QStringLiteral("one\n")))
        return QString();
    gitRun(dir, {QStringLiteral("add"), QStringLiteral(".")});
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("A")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("f.txt"), QStringLiteral("one\ntwo\n")))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("B")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-b"), QStringLiteral("feature")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("g.txt"), QStringLiteral("feature\n")))
        return QString();
    gitRun(dir, {QStringLiteral("add"), QStringLiteral(".")});
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("F")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("main")}))
        return QString();
    if (!writeFile(dir, QStringLiteral("f.txt"), QStringLiteral("one\ntwo\nthree\n")))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("C")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("merge"), QStringLiteral("feature"), QStringLiteral("-m"), QStringLiteral("M")}))
        return QString();
    return dir;
}

QString tst_GraphModel::makeOctopusRepo()
{
    const QString dir = m_temp->filePath(QStringLiteral("octopus"));
    if (!QDir().mkpath(dir))
        return QString();
    if (!gitRun(dir, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main")}))
        return QString();
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("Test User")});
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("t@example.com")});

    if (!writeFile(dir, QStringLiteral("base.txt"), QStringLiteral("base\n")))
        return QString();
    gitRun(dir, {QStringLiteral("add"), QStringLiteral(".")});
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("A")}))
        return QString();
    for (int i = 1; i <= 3; ++i) {
        // each branch grows independently from main so the merge is a real
        // octopus (chained branches would just fast-forward)
        if (!gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("-b"),
                          QStringLiteral("b%1").arg(i), QStringLiteral("main")}))
            return QString();
        if (!writeFile(dir, QStringLiteral("b%1.txt").arg(i), QStringLiteral("branch %1\n").arg(i)))
            return QString();
        gitRun(dir, {QStringLiteral("add"), QStringLiteral(".")});
        if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"),
                          QStringLiteral("B%1").arg(i)}))
            return QString();
    }
    if (!gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("main")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("merge"), QStringLiteral("b1"), QStringLiteral("b2"),
                      QStringLiteral("b3"), QStringLiteral("-m"), QStringLiteral("O")}))
        return QString();
    return dir;
}

QString tst_GraphModel::makeOrphanRepo()
{
    const QString dir = m_temp->filePath(QStringLiteral("orphan"));
    if (!QDir().mkpath(dir))
        return QString();
    if (!gitRun(dir, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main")}))
        return QString();
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("Test User")});
    gitRun(dir, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("t@example.com")});

    if (!writeFile(dir, QStringLiteral("f.txt"), QStringLiteral("one\n")))
        return QString();
    gitRun(dir, {QStringLiteral("add"), QStringLiteral(".")});
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("A")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("--allow-empty"), QStringLiteral("-m"), QStringLiteral("B")}))
        return QString();
    // a second, unrelated history root
    if (!gitRun(dir, {QStringLiteral("checkout"), QStringLiteral("--orphan"), QStringLiteral("lonely")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("--allow-empty"), QStringLiteral("-m"), QStringLiteral("X1")}))
        return QString();
    if (!gitRun(dir, {QStringLiteral("commit"), QStringLiteral("--allow-empty"), QStringLiteral("-m"), QStringLiteral("X2")}))
        return QString();
    return dir;
}

void tst_GraphModel::fixtureLinearRepo()
{
    const QString dir = makeLinearRepo(4);
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    GraphModel model(&git);
    QVERIFY(model.reload());
    QCOMPARE(model.rowCount(), 4);
    QCOMPARE(model.errorString(), QString());
    QCOMPARE(model.laneCount(), 1);
    for (int row = 0; row < model.rowCount(); ++row)
        QCOMPARE(model.commitLane(row), 0);
    // each commit links to its parent, the oldest is the root
    QCOMPARE(model.edges().size(), 3);
    QVERIFY(model.commit(3).parents.isEmpty());
}

void tst_GraphModel::fixtureBranchMergeRepo()
{
    const QString dir = makeBranchMergeRepo();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    GraphModel model(&git);
    QVERIFY(model.reload());
    QCOMPARE(model.rowCount(), 5);

    const QString shaA = shaOf(dir, QStringLiteral("A"));
    const QString shaB = shaOf(dir, QStringLiteral("B"));
    const QString shaC = shaOf(dir, QStringLiteral("C"));
    const QString shaF = shaOf(dir, QStringLiteral("F"));
    const QString shaM = shaOf(dir, QStringLiteral("M"));
    QVERIFY(!shaA.isEmpty() && !shaB.isEmpty() && !shaC.isEmpty());
    QVERIFY(!shaF.isEmpty() && !shaM.isEmpty());

    // parents parsed from git (%P)
    const GitService::GraphCommit m = model.commit(model.rowForSha(shaM));
    QCOMPARE(m.parents.at(0), shaC);   // first parent: the main line
    QCOMPARE(m.parents.at(1), shaF);

    // lane layout independent of the C/F listing order
    QCOMPARE(model.laneCount(), 2);
    QCOMPARE(model.commitLane(model.rowForSha(shaM)), 0);
    QCOMPARE(model.commitLane(model.rowForSha(shaC)), 0);
    QCOMPARE(model.commitLane(model.rowForSha(shaF)), 1);
    QCOMPARE(model.commitLane(model.rowForSha(shaB)), 0);
    QCOMPARE(model.commitLane(model.rowForSha(shaA)), 0);

    // the merge's second-parent edge is the non-emphasized one
    bool foundSecondParentEdge = false;
    for (const GraphModel::Edge &e : model.edges()) {
        if (e.fromRow == model.rowForSha(shaM) && e.toRow == model.rowForSha(shaF)) {
            QCOMPARE(e.firstParent, false);
            foundSecondParentEdge = true;
        }
    }
    QVERIFY(foundSecondParentEdge);
}

void tst_GraphModel::fixtureOctopusRepo()
{
    const QString dir = makeOctopusRepo();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    GraphModel model(&git);
    QVERIFY(model.reload());
    QCOMPARE(model.rowCount(), 5);

    const QString shaA = shaOf(dir, QStringLiteral("A"));
    const QString shaO = shaOf(dir, QStringLiteral("O"));
    const QString shaB1 = shaOf(dir, QStringLiteral("B1"));
    const QString shaB2 = shaOf(dir, QStringLiteral("B2"));
    const QString shaB3 = shaOf(dir, QStringLiteral("B3"));

    const GitService::GraphCommit o = model.commit(model.rowForSha(shaO));
    QCOMPARE(o.parents.size(), 3);
    QCOMPARE(o.parents.at(0), shaB1);

    // the octopus needs one lane per merged branch
    QCOMPARE(model.laneCount(), 3);
    const QList<int> branchLanes = {model.commitLane(model.rowForSha(shaB1)),
                                    model.commitLane(model.rowForSha(shaB2)),
                                    model.commitLane(model.rowForSha(shaB3))};
    QVERIFY(branchLanes.contains(0) && branchLanes.contains(1) && branchLanes.contains(2));

    // two non-emphasized edges (the second and third merge parents)
    int nonFirstParentEdges = 0;
    for (const GraphModel::Edge &e : model.edges())
        if (!e.firstParent)
            ++nonFirstParentEdges;
    QCOMPARE(nonFirstParentEdges, 2);
}

void tst_GraphModel::fixtureOrphanRootRepo()
{
    const QString dir = makeOrphanRepo();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    GraphModel model(&git);
    QVERIFY(model.reload());
    QCOMPARE(model.rowCount(), 4);

    const QString shaA = shaOf(dir, QStringLiteral("A"));
    const QString shaB = shaOf(dir, QStringLiteral("B"));
    const QString shaX1 = shaOf(dir, QStringLiteral("X1"));
    const QString shaX2 = shaOf(dir, QStringLiteral("X2"));

    // two unrelated roots, both listed (--all) and drawn as termini
    QVERIFY(model.commit(model.rowForSha(shaA)).parents.isEmpty());
    QVERIFY(model.commit(model.rowForSha(shaX1)).parents.isEmpty());
    QVERIFY(!model.commit(model.rowForSha(shaB)).parents.isEmpty());
    QVERIFY(!model.commit(model.rowForSha(shaX2)).parents.isEmpty());

    // the X chain is connected only within itself
    const int rowX1 = model.rowForSha(shaX1);
    const int rowX2 = model.rowForSha(shaX2);
    bool xEdge = false;
    for (const GraphModel::Edge &e : model.edges()) {
        if (e.toRow == rowX1)
            QCOMPARE(e.fromRow, rowX2);
        if (e.fromRow == rowX2)
            xEdge = true;
    }
    QVERIFY(xEdge);
}

void tst_GraphModel::fixtureEmptyRepo()
{
    const QString dir = m_temp->filePath(QStringLiteral("empty"));
    QVERIFY(QDir().mkpath(dir));
    QVERIFY(gitRun(dir, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main")}));
    GitService git(dir);
    GraphModel model(&git);
    QVERIFY(model.reload());   // no commits is not an error
    QCOMPARE(model.rowCount(), 0);
    QCOMPARE(model.laneCount(), 0);
    QVERIFY(model.edges().isEmpty());
}

void tst_GraphModel::fixtureLaneStabilityAcrossReloads()
{
    const QString dir = makeBranchMergeRepo();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    GraphModel model(&git);
    QVERIFY(model.reload());
    const QString first = edgeDump(&model);
    for (int i = 0; i < 3; ++i) {
        QVERIFY(model.reload());
        QCOMPARE(edgeDump(&model), first);
    }
    // lanes stay in range and colors stay attached to them
    for (int row = 0; row < model.rowCount(); ++row) {
        QVERIFY(model.commitLane(row) >= 0);
        QVERIFY(model.commitLane(row) < model.laneCount());
    }
}

void tst_GraphModel::tableModelRoles()
{
    const QString dir = makeBranchMergeRepo();
    QVERIFY2(!dir.isEmpty(), "fixture creation failed");
    GitService git(dir);
    GraphModel model(&git);
    QVERIFY(model.reload());

    QCOMPARE(model.columnCount(), GraphModel::ColumnCount);
    QCOMPARE(model.headerData(GraphModel::ColGraph, Qt::Horizontal).toString(), QStringLiteral("Graph"));
    QCOMPARE(model.headerData(GraphModel::ColMessage, Qt::Horizontal).toString(), QStringLiteral("Message"));

    const QModelIndex first = model.index(0, GraphModel::ColSha);
    QCOMPARE(first.data(Qt::DisplayRole).toString().size(), 8);
    QCOMPARE(first.data(Qt::UserRole).toString().size(), 40);
    QCOMPARE(model.index(0, GraphModel::ColMessage).data().toString(), QStringLiteral("M"));
    QVERIFY(!model.index(0, GraphModel::ColRefs).data().toString().isEmpty());
    QVERIFY(!model.index(0, GraphModel::ColAuthor).data().toString().isEmpty());
    QVERIFY(!model.index(0, GraphModel::ColDate).data().toString().isEmpty());

    // accessors tolerate bad rows
    QCOMPARE(model.commit(-1).sha, QString());
    QCOMPARE(model.commit(model.rowCount() + 5).sha, QString());
    QCOMPARE(model.commitLane(-1), -1);
    QCOMPARE(model.rowForSha(QStringLiteral("no-such-sha")), -1);
    QCOMPARE(model.sha(-1), QString());
}

QTEST_GUILESS_MAIN(tst_GraphModel)
#include "tst_graphmodel.moc"
