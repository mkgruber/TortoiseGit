#include "dialogs/RevisionGraphDialog.h"

#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QPlainTextEdit>
#include <QSplitter>
#include <QTableWidget>
#include <QTableView>
#include <QVBoxLayout>

#include "GraphDelegate.h"
#include "gitservice.h"
#include "models/GraphModel.h"

QString RevisionGraphDialog::statusLabelText() const
{
    return m_statusLabel ? m_statusLabel->text() : QString();
}

RevisionGraphDialog::RevisionGraphDialog(GitService *git, const QString &startSha, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("revisionGraphDialog"));
    setWindowTitle(tr("TortoiseGit - Revision graph (%1)").arg(git->workDir()));
    resize(1100, 650);

    m_model = new GraphModel(git, this);
    m_delegate = new GraphDelegate(m_model, this);

    m_graphTable = new QTableView(this);
    m_graphTable->setObjectName(QStringLiteral("graphTable"));
    m_graphTable->setModel(m_model);
    m_graphTable->setItemDelegateForColumn(GraphModel::ColGraph, m_delegate);
    m_graphTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_graphTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_graphTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_graphTable->setShowGrid(false);
    m_graphTable->verticalHeader()->hide();
    m_graphTable->horizontalHeader()->setStretchLastSection(true);

    m_messageView = new QPlainTextEdit(this);
    m_messageView->setObjectName(QStringLiteral("messageView"));
    m_messageView->setReadOnly(true);

    m_changesTable = new QTableWidget(this);
    m_changesTable->setObjectName(QStringLiteral("changesTable"));
    m_changesTable->setColumnCount(2);
    m_changesTable->setHorizontalHeaderLabels({tr("Action"), tr("Path")});
    m_changesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_changesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_changesTable->horizontalHeader()->setStretchLastSection(true);
    m_changesTable->verticalHeader()->hide();

    auto *detailsSplitter = new QSplitter(Qt::Horizontal, this);
    detailsSplitter->addWidget(m_messageView);
    detailsSplitter->addWidget(m_changesTable);
    detailsSplitter->setStretchFactor(0, 3);
    detailsSplitter->setStretchFactor(1, 4);

    auto *mainSplitter = new QSplitter(Qt::Vertical, this);
    mainSplitter->addWidget(m_graphTable);
    mainSplitter->addWidget(detailsSplitter);
    mainSplitter->setStretchFactor(0, 3);
    mainSplitter->setStretchFactor(1, 2);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));

    auto *root = new QVBoxLayout(this);
    root->addWidget(mainSplitter, 1);
    root->addWidget(m_statusLabel);

    connect(m_graphTable->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &RevisionGraphDialog::onRevisionSelected);

    if (!m_model->reload()) {
        m_statusLabel->setText(tr("git log failed: %1").arg(m_model->errorString()));
        return;
    }

    // The graph column is as wide as the lane count demands; the table view
    // scrolls horizontally when it does not fit (many lanes).
    m_graphTable->setColumnWidth(GraphModel::ColGraph, m_delegate->graphColumnWidth());
    m_statusLabel->setText(tr("%1 revision(s), %2 lane(s).")
                               .arg(m_model->rowCount())
                               .arg(m_model->laneCount()));

    const int startRow = startSha.isEmpty() ? 0 : m_model->rowForSha(startSha);
    if (m_model->rowCount() > 0)
        m_graphTable->selectRow(startRow >= 0 ? startRow : 0);
}

void RevisionGraphDialog::onRevisionSelected()
{
    const QModelIndex index = m_graphTable->currentIndex();
    if (!index.isValid()) {
        m_messageView->clear();
        m_changesTable->setRowCount(0);
        return;
    }
    const GitService::GraphCommit commit = m_model->commit(index.row());

    QString message = commit.subject;
    if (!commit.body.isEmpty())
        message += QStringLiteral("\n\n") + commit.body;
    m_messageView->setPlainText(message);

    bool ok = false;
    QString error;
    const QList<GitService::FileChange> changes = m_git->changedFiles(commit.sha, &ok, &error);
    if (!ok) {
        m_changesTable->setRowCount(0);
        m_statusLabel->setText(tr("git diff-tree failed: %1").arg(error));
        return;
    }
    m_changesTable->setRowCount(changes.size());
    int row = 0;
    for (const GitService::FileChange &change : changes) {
        const QString path = change.oldPath.isEmpty()
            ? change.path
            : QStringLiteral("%1 (from %2)").arg(change.path, change.oldPath);
        m_changesTable->setItem(row, 0, new QTableWidgetItem(change.statusText()));
        m_changesTable->setItem(row, 1, new QTableWidgetItem(path));
        ++row;
    }
}
