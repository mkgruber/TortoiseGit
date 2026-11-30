#pragma once

#include <QAbstractTableModel>
#include <QColor>
#include <QList>
#include <QVector>

#include "gitservice.h"

// Revision graph model: a table over `git log --all --topo-order` data with a
// lane layout computed from the parent lists, the data source of the Revision
// Graph dialog (the upstream /command:revisiongraph equivalent).
//
// The model is widget-free and headless-testable. Commits come either from git
// (reload(), via GitService::graphCommits) or injected directly (setCommits())
// so the lane assignment can be unit tested on synthetic topological orders.
//
// Lane algorithm (gitk/"git log --graph" style, computed in one pass over the
// topologically ordered commits, newest first):
// - A lane is a carrier slot for exactly one pending parent; a commit is drawn
//   on the lowest lane whose pending parent it resolves ("waiting" map).
// - The first parent keeps the commit's lane (that edge is the dominant,
//   emphasized one); extra parents of a merge reserve new (lowest free) lanes
//   and fan out; lanes freed by a resolved parent or a root commit are reused
//   lowest-first, keeping the lane count compact and the assignment stable.
// - Edges are recorded node-to-node: each entry waiting for a parent knows the
//   row/lane of its origin commit; when the parent commit is reached, the edge
//   is completed into the parent's (row, lane). Parents outside the loaded
//   window keep toRow == -1 (the view draws them as lines continuing below).
class GraphModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column
    {
        ColGraph = 0,   // lane graph, painted by the GraphDelegate
        ColSha,
        ColRefs,
        ColAuthor,
        ColDate,
        ColMessage,
        ColumnCount
    };

    // A drawn connection between two commits (or toward the window bottom).
    struct Edge
    {
        int fromRow = -1;   // child commit row
        int fromLane = -1;  // child commit lane
        int toRow = -1;      // parent commit row; -1 = parent not in the loaded window
        int toLane = -1;    // lane the line travels in below the child
        bool firstParent = false;

        bool operator==(const Edge &other) const
        {
            return fromRow == other.fromRow && fromLane == other.fromLane
                && toRow == other.toRow && toLane == other.toLane
                && firstParent == other.firstParent;
        }
    };

    static constexpr int DefaultMaxCommits = 2000;

    // git == nullptr is allowed for the headless injection use case
    // (setCommits); reload() then must not be called.
    explicit GraphModel(GitService *git = nullptr, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    // Loads commits from git (--all, topologically ordered). False + errorString()
    // on a git failure; a repository without commits is not an error.
    bool reload(int maxCount = DefaultMaxCommits);

    // Headless entry point: inject commits that are already topologically
    // ordered (children before parents) and unique. The lane layout is
    // recomputed; no git access happens in this call.
    void setCommits(const QList<GitService::GraphCommit> &commits);

    GitService::GraphCommit commit(int row) const;
    QString sha(int row) const;
    int rowForSha(const QString &sha) const;

    int commitLane(int row) const;
    int laneCount() const { return m_laneCount; }
    QList<Edge> edges() const { return m_edges; }
    int maxCommits() const { return m_maxCommits; }

    // Deterministic lane palette: the golden-angle walk keeps adjacent lanes
    // distinguishable; the color depends only on the lane index (stable across
    // reloads and runs).
    static QColor laneColor(int lane);

    QString errorString() const { return m_error; }

private:
    void buildLanes();

    GitService *m_git;
    QList<GitService::GraphCommit> m_commits;
    QVector<int> m_lanes;   // per row: lane index of the commit (-1 = unset)
    QList<Edge> m_edges;
    int m_laneCount = 0;
    int m_maxCommits = DefaultMaxCommits;
    QString m_error;
};
