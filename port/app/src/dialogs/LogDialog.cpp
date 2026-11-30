#include "dialogs/LogDialog.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QTableView>
#include <QVBoxLayout>

#include "gitservice.h"
#include "models/LogModel.h"

QString LogDialog::statusLabelText() const
{
    return m_statusLabel ? m_statusLabel->text() : QString();
}

LogDialog::LogDialog(GitService *git, QWidget *parent)    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("logDialog"));
    setWindowTitle(tr("TortoiseGit - Log (%1)").arg(git->workDir()));
    resize(1100, 650);

    m_model = new LogModel(git, this);

    m_logTable = new QTableView(this);
    m_logTable->setObjectName(QStringLiteral("logTable"));
    m_logTable->setModel(m_model);
    m_logTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_logTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_logTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_logTable->setShowGrid(false);
    m_logTable->verticalHeader()->hide();
    m_logTable->horizontalHeader()->setStretchLastSection(true);
    m_logTable->setContextMenuPolicy(Qt::CustomContextMenu);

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
    mainSplitter->addWidget(m_logTable);
    mainSplitter->addWidget(detailsSplitter);
    mainSplitter->setStretchFactor(0, 3);
    mainSplitter->setStretchFactor(1, 2);

    m_loadMoreButton = new QPushButton(tr("Load more"), this);
    m_loadMoreButton->setObjectName(QStringLiteral("loadMoreButton"));

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));

    auto *root = new QVBoxLayout(this);
    root->addWidget(mainSplitter, 1);
    auto *bottomRow = new QHBoxLayout();
    bottomRow->addWidget(m_statusLabel, 1);
    bottomRow->addWidget(m_loadMoreButton);
    root->addLayout(bottomRow);

    connect(m_logTable->selectionModel(), &QItemSelectionModel::selectionChanged, this, &LogDialog::onRevisionSelected);
    connect(m_loadMoreButton, &QPushButton::clicked, this, &LogDialog::onLoadMore);
    connect(m_logTable, &QTableView::customContextMenuRequested, this, &LogDialog::onContextMenu);

    if (!m_model->reload()) {
        m_statusLabel->setText(tr("git log failed: %1").arg(m_model->errorString()));
    } else {
        m_statusLabel->setText(tr("%1 revision(s) loaded.").arg(m_model->rowCount()));
        if (m_model->rowCount() > 0)
            m_logTable->selectRow(0);
    }
    m_loadMoreButton->setEnabled(m_model->rowCount() > 0);
}

void LogDialog::onRevisionSelected()
{
    const QModelIndex index = m_logTable->currentIndex();
    if (!index.isValid()) {
        m_messageView->clear();
        m_changesTable->setRowCount(0);
        return;
    }
    const GitService::LogEntry entry = m_model->entry(index.row());

    QString message = entry.subject;
    if (!entry.body.isEmpty())
        message += QStringLiteral("\n\n") + entry.body;
    m_messageView->setPlainText(message);

    bool ok = false;
    QString error;
    const QList<GitService::FileChange> changes = m_git->changedFiles(entry.sha, &ok, &error);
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

void LogDialog::onLoadMore()
{
    if (!m_model->loadMore()) {
        if (!m_model->errorString().isEmpty()) {
            m_statusLabel->setText(tr("git log failed: %1").arg(m_model->errorString()));
        } else {
            m_loadMoreButton->setEnabled(false);
            m_statusLabel->setText(tr("All revisions loaded."));
        }
        return;
    }
    m_statusLabel->setText(tr("%1 revision(s) loaded.").arg(m_model->rowCount()));
}

void LogDialog::onContextMenu(const QPoint &pos)
{
    const QModelIndex index = m_logTable->indexAt(pos);
    if (!index.isValid())
        return;
    m_logTable->setCurrentIndex(index);

    QMenu menu(this);
    menu.addAction(tr("Create branch at this revision..."), this, &LogDialog::onCreateBranchAtRevision);
    menu.addAction(tr("Create tag at this revision..."), this, &LogDialog::onCreateTagAtRevision);
    menu.addAction(tr("Checkout this revision"), this, &LogDialog::onSwitchToRevision);
    menu.addAction(tr("Copy SHA"), this, &LogDialog::onCopySha);
    menu.exec(m_logTable->viewport()->mapToGlobal(pos));
}

void LogDialog::onCreateBranchAtRevision()
{
    const QModelIndex index = m_logTable->currentIndex();
    if (!index.isValid())
        return;
    const GitService::LogEntry entry = m_model->entry(index.row());

    bool accepted = false;
    const QString name = QInputDialog::getText(this, tr("Create branch"),
                                                tr("Branch name:"), QLineEdit::Normal, QString(), &accepted);
    if (!accepted || name.trimmed().isEmpty())
        return;

    const GitService::Result r = m_git->createBranch(name.trimmed(), entry.sha);
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Create branch failed"), r.combinedError());
        return;
    }
    m_model->reload();
    m_statusLabel->setText(tr("Created branch '%1' at %2.").arg(name, entry.sha.left(8)));
}

void LogDialog::onSwitchToRevision()
{
    const QModelIndex index = m_logTable->currentIndex();
    if (!index.isValid())
        return;
    const GitService::LogEntry entry = m_model->entry(index.row());

    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, tr("Switch to revision"),
        tr("Checkout revision %1 (detached HEAD)?").arg(entry.sha.left(8)),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    const GitService::Result r = m_git->switchToRevision(entry.sha);
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Switch failed"), r.combinedError());
        return;
    }
    m_model->reload();
    m_statusLabel->setText(tr("Switched to %1.").arg(entry.sha.left(8)));
}

void LogDialog::onCreateTagAtRevision()
{
    const QModelIndex index = m_logTable->currentIndex();
    if (!index.isValid())
        return;
    const GitService::LogEntry entry = m_model->entry(index.row());

    bool accepted = false;
    const QString name = QInputDialog::getText(this, tr("Create tag"),
                                                tr("Tag name:"), QLineEdit::Normal, QString(), &accepted);
    if (!accepted || name.trimmed().isEmpty())
        return;

    // A message creates an annotated tag; leaving it empty creates a
    // lightweight one (like the upstream tag dialog).
    const QString message = QInputDialog::getMultiLineText(this, tr("Create tag"),
        tr("Tag message (empty for a lightweight tag):"), QString(), &accepted);
    if (!accepted)
        return;

    const GitService::Result r = m_git->createTag(name.trimmed(), entry.sha, message);
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Create tag failed"), r.combinedError());
        return;
    }
    m_model->reload();
    m_statusLabel->setText(tr("Created tag '%1' at %2.").arg(name.trimmed(), entry.sha.left(8)));
}

void LogDialog::onCopySha()
{
    const QModelIndex index = m_logTable->currentIndex();
    if (!index.isValid())
        return;
    const GitService::LogEntry entry = m_model->entry(index.row());
    QGuiApplication::clipboard()->setText(entry.sha);
    m_statusLabel->setText(tr("Copied %1 to the clipboard.").arg(entry.sha.left(8)));
}
