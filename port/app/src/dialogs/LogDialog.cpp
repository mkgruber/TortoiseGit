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
#include "toollauncher.h"
#include "dialogs/RevisionGraphDialog.h"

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
    m_changesTable->setContextMenuPolicy(Qt::CustomContextMenu);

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
    connect(m_changesTable, &QTableWidget::customContextMenuRequested, this, &LogDialog::onFileContextMenu);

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
        m_currentSha.clear();
        m_currentChanges.clear();
        return;
    }
    const GitService::LogEntry entry = m_model->entry(index.row());
    m_currentSha = entry.sha;

    QString message = entry.subject;
    if (!entry.body.isEmpty())
        message += QStringLiteral("\n\n") + entry.body;
    m_messageView->setPlainText(message);

    bool ok = false;
    QString error;
    const QList<GitService::FileChange> changes = m_git->changedFiles(entry.sha, &ok, &error);
    m_currentChanges = changes;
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
    menu.addAction(tr("Show changes (unified diff)"), this, &LogDialog::onShowChangesUnified);
    menu.addAction(tr("Revision graph"), this, &LogDialog::onOpenRevisionGraph);
    menu.addAction(tr("Copy SHA"), this, &LogDialog::onCopySha);
    menu.exec(m_logTable->viewport()->mapToGlobal(pos));
}

void LogDialog::onFileContextMenu(const QPoint &pos)
{
    const int row = m_changesTable->rowAt(pos.y());
    if (row < 0 || row >= m_currentChanges.size() || m_currentSha.isEmpty())
        return;
    m_changesTable->selectRow(row);

    QMenu menu(this);
    // Blame makes no sense for a file that no longer exists in this revision.
    if (!m_currentChanges.at(row).status.startsWith(QLatin1Char('D')))
        menu.addAction(tr("Blame"), this, &LogDialog::onBlameFile);
    menu.addAction(tr("Show changes (unified diff)"), this, &LogDialog::onShowFileChangesUnified);
    menu.exec(m_changesTable->viewport()->mapToGlobal(pos));
}

void LogDialog::showDiffInUdiff(const QString &diff, const QString &context)
{
    // tortoiseudiff is started detached with the diff in a temp file (the
    // app never blocks on the tool and does not track its lifetime).
    QString error;
    const QString diffFile = ToolLauncher::writeDiffTempFile(diff, &error);
    if (diffFile.isEmpty()) {
        QMessageBox::critical(this, tr("TortoiseUDiff"), error);
        return;
    }
    const ToolLauncher::Launch launch = ToolLauncher::udiff(m_git->workDir(), diffFile);
    if (!ToolLauncher::startDetached(launch)) {
        QMessageBox::warning(this, tr("TortoiseUDiff"),
                             ToolLauncher::missingToolMessage(QStringLiteral("tortoiseudiff")));
        return;
    }
    m_statusLabel->setText(tr("Opened %1 in TortoiseUDiff.").arg(context));
}

void LogDialog::onShowChangesUnified()
{
    const QModelIndex index = m_logTable->currentIndex();
    if (!index.isValid())
        return;
    const GitService::LogEntry entry = m_model->entry(index.row());

    bool ok = false;
    QString error;
    const QString diff = m_git->revisionDiff(entry.sha, QString(), &ok, &error);
    if (!ok) {
        QMessageBox::critical(this, tr("Show changes"), error);
        return;
    }
    showDiffInUdiff(diff, tr("revision %1").arg(entry.sha.left(8)));
}

void LogDialog::onShowFileChangesUnified()
{
    const int row = m_changesTable->currentRow();
    if (row < 0 || row >= m_currentChanges.size() || m_currentSha.isEmpty())
        return;
    const GitService::FileChange change = m_currentChanges.at(row);
    const QString path = change.path;

    bool ok = false;
    QString error;
    const QString diff = m_git->revisionDiff(m_currentSha, path, &ok, &error);
    if (!ok) {
        QMessageBox::critical(this, tr("Show changes"), error);
        return;
    }
    showDiffInUdiff(diff, path);
}

void LogDialog::onBlameFile()
{
    const int row = m_changesTable->currentRow();
    if (row < 0 || row >= m_currentChanges.size() || m_currentSha.isEmpty())
        return;
    const QString path = m_currentChanges.at(row).path;

    // Section B1: tortoiseblame <file> --rev <rev>, started detached.
    const ToolLauncher::Launch launch = ToolLauncher::blame(m_git->workDir(), path, m_currentSha);
    if (!ToolLauncher::startDetached(launch)) {
        QMessageBox::warning(this, tr("Blame"),
                             ToolLauncher::missingToolMessage(QStringLiteral("tortoiseblame")));
        return;
    }
    m_statusLabel->setText(tr("Blaming %1 (revision %2).").arg(path, m_currentSha.left(8)));
}

void LogDialog::onOpenRevisionGraph()
{
    const QModelIndex index = m_logTable->currentIndex();
    if (!index.isValid())
        return;
    const GitService::LogEntry entry = m_model->entry(index.row());

    // The graph opens as its own window next to the log (modeless), like the
    // upstream revision graph; it is parented here so it closes with the log.
    auto *graph = new RevisionGraphDialog(m_git, entry.sha, this);
    graph->setAttribute(Qt::WA_DeleteOnClose);
    graph->show();
    graph->raise();
    m_statusLabel->setText(tr("Opened the revision graph at %1.").arg(entry.sha.left(8)));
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
