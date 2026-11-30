#include "models/GraphModel.h"

#include <QHash>
#include <QVector>

GraphModel::GraphModel(GitService *git, QObject *parent)
    : QAbstractTableModel(parent), m_git(git)
{
}

int GraphModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_commits.size();
}

int GraphModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant GraphModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_commits.size() || index.column() >= ColumnCount)
        return {};
    const GitService::GraphCommit &c = m_commits.at(index.row());

    if (role == Qt::UserRole)
        return c.sha;

    switch (index.column()) {
    case ColGraph:
        if (role == Qt::DisplayRole)
            return QStringLiteral("*");
        break;
    case ColSha:
        if (role == Qt::DisplayRole)
            return c.sha.left(8);
        if (role == Qt::ToolTipRole || role == Qt::UserRole)
            return c.sha;
        break;
    case ColRefs:
        if (role == Qt::DisplayRole)
            return c.refs;
        break;
    case ColAuthor:
        if (role == Qt::DisplayRole)
            return c.author;
        break;
    case ColDate:
        if (role == Qt::DisplayRole)
            return c.date;
        break;
    case ColMessage:
        if (role == Qt::DisplayRole)
            return c.subject;
        if (role == Qt::ToolTipRole)
            return c.body.isEmpty() ? c.subject : c.subject + QStringLiteral("\n\n") + c.body;
        break;
    }
    return {};
}

QVariant GraphModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section) {
    case ColGraph: return tr("Graph");
    case ColSha: return tr("SHA");
    case ColRefs: return tr("Refs");
    case ColAuthor: return tr("Author");
    case ColDate: return tr("Date");
    case ColMessage: return tr("Message");
    }
    return {};
}

bool GraphModel::reload(int maxCount)
{
    bool ok = false;
    QString error;
    const QList<GitService::GraphCommit> commits = m_git->graphCommits(maxCount, &ok, &error);

    beginResetModel();
    m_commits = commits;
    m_maxCommits = maxCount;
    buildLanes();
    endResetModel();

    m_error = ok ? QString() : error;
    return ok;
}

void GraphModel::setCommits(const QList<GitService::GraphCommit> &commits)
{
    beginResetModel();
    m_commits = commits;
    buildLanes();
    endResetModel();
    m_error.clear();
}

void GraphModel::buildLanes()
{
    m_edges.clear();
    m_lanes.resize(m_commits.size());
    m_lanes.fill(-1);

    // One pending edge per (child, parent) pair. carrierLane is the lane the
    // line travels in below the child (reserved space); parentIndex records
    // which parent of the child this is (0 = first parent = emphasized).
    struct Pending
    {
        int originRow = -1;
        int originLane = -1;
        int carrierLane = -1;
        int parentIndex = 0;
    };

    QHash<QString, QVector<Pending>> waiting;   // pending parent sha -> pending edges
    QVector<QString> laneTarget;                // per lane: sha it travels toward, empty = free
    const auto allocateLane = [&laneTarget]() -> int {
        for (int i = 0; i < laneTarget.size(); ++i) {
            if (laneTarget.at(i).isEmpty())
                return i;
        }
        laneTarget.append(QString());
        return static_cast<int>(laneTarget.size()) - 1;
    };

    for (int row = 0; row < m_commits.size(); ++row) {
        GitService::GraphCommit &commit = m_commits[row];
        const QVector<Pending> pending = waiting.take(commit.sha);

        int lane;
        if (!pending.isEmpty()) {
            // The commit resolves one or more pending edges: it is drawn on
            // the lowest carrying lane; the other carriers are freed.
            lane = pending.first().carrierLane;
            for (const Pending &p : pending)
                lane = qMin(lane, p.carrierLane);
            for (const Pending &p : pending) {
                m_edges.append(Edge{p.originRow, p.originLane, row, lane, p.parentIndex == 0});
                if (p.carrierLane != lane)
                    laneTarget[p.carrierLane] = QString();
            }
        } else {
            // Not awaited by anything: a new head (orphan branch tip, first
            // commit, second root) starts on the lowest free lane.
            lane = allocateLane();
        }
        m_lanes[row] = lane;

        if (commit.parents.isEmpty()) {
            // Root commit: the lane ends here.
            laneTarget[lane] = QString();
            continue;
        }

        // First parent keeps the commit's lane (the emphasized edge).
        laneTarget[lane] = commit.parents.at(0);
        Pending first{row, lane, lane, 0};
        waiting[commit.parents.at(0)].append(first);

        // Extra parents fan out into their own lanes; if the parent is
        // already awaited by another lane, that lane carries the line and
        // the edge joins it when the parent is reached.
        for (int j = 1; j < commit.parents.size(); ++j) {
            const QString &parent = commit.parents.at(j);
            int carrier = -1;
            const auto known = waiting.constFind(parent);
            if (known != waiting.constEnd()) {
                for (const Pending &p : known.value()) {
                    if (p.carrierLane >= 0) {
                        carrier = p.carrierLane;
                        break;
                    }
                }
            }
            if (carrier < 0) {
                carrier = allocateLane();
                laneTarget[carrier] = parent;
            }
            Pending extra{row, lane, carrier, j};
            waiting[parent].append(extra);
        }
    }

    // Parents outside the loaded window: their edges continue below the
    // last row (toRow == -1) in the lane that carries them.
    for (auto it = waiting.constBegin(); it != waiting.constEnd(); ++it) {
        for (const Pending &p : it.value())
            m_edges.append(Edge{p.originRow, p.originLane, -1, p.carrierLane, p.parentIndex == 0});
    }

    m_laneCount = laneTarget.size();
}

GitService::GraphCommit GraphModel::commit(int row) const
{
    if (row < 0 || row >= m_commits.size())
        return GitService::GraphCommit();
    return m_commits.at(row);
}

QString GraphModel::sha(int row) const
{
    if (row < 0 || row >= m_commits.size())
        return QString();
    return m_commits.at(row).sha;
}

int GraphModel::rowForSha(const QString &sha) const
{
    for (int row = 0; row < m_commits.size(); ++row) {
        if (m_commits.at(row).sha == sha)
            return row;
    }
    return -1;
}

int GraphModel::commitLane(int row) const
{
    if (row < 0 || row >= m_lanes.size())
        return -1;
    return m_lanes.at(row);
}

QColor GraphModel::laneColor(int lane)
{
    // Deterministic golden-angle walk around the hue circle; adjacent lanes
    // stay distinguishable and the palette is identical on every machine.
    const int hue = (static_cast<int>(lane * 137.508) % 360 + 360) % 360;
    return QColor::fromHsl(hue, 190, 130);
}
