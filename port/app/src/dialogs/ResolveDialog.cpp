#include "dialogs/ResolveDialog.h"

#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include "gitservice.h"
#include "toollauncher.h"

ResolveDialog::ResolveDialog(GitService *git, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("resolveDialog"));
    setWindowTitle(tr("TortoiseGit - Resolve (%1)").arg(git->workDir()));
    resize(700, 420);

    auto *root = new QVBoxLayout(this);

    m_conflictsTable = new QTableWidget(this);
    m_conflictsTable->setObjectName(QStringLiteral("conflictsTable"));
    m_conflictsTable->setColumnCount(2);
    m_conflictsTable->setHorizontalHeaderLabels({tr("Path"), tr("Status")});
    m_conflictsTable->horizontalHeader()->setStretchLastSection(true);
    m_conflictsTable->verticalHeader()->hide();
    m_conflictsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_conflictsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_conflictsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    root->addWidget(m_conflictsTable, 1);

    auto *noteLabel = new QLabel(
        tr("Open a conflict in TortoiseMerge or the configured merge tool, then stage the path "
           "to mark it resolved. TortoiseMerge writes the working-tree file when you save."), this);
    noteLabel->setObjectName(QStringLiteral("noteLabel"));
    noteLabel->setWordWrap(true);
    root->addWidget(noteLabel);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    root->addWidget(m_statusLabel);

    m_stageButton = new QPushButton(tr("Stage"), this);
    m_stageButton->setObjectName(QStringLiteral("stageButton"));
    m_unstageButton = new QPushButton(tr("Unstage"), this);
    m_unstageButton->setObjectName(QStringLiteral("unstageButton"));
    m_resolveButton = new QPushButton(tr("Mark resolved"), this);
    m_resolveButton->setObjectName(QStringLiteral("resolveButton"));
    m_mergetoolButton = new QPushButton(tr("Open in merge tool"), this);
    m_mergetoolButton->setObjectName(QStringLiteral("mergetoolButton"));
    m_tortoisemergeButton = new QPushButton(tr("Open in TortoiseMerge"), this);
    m_tortoisemergeButton->setObjectName(QStringLiteral("tortoisemergeButton"));
    m_abortButton = new QPushButton(tr("Abort merge"), this);
    m_abortButton->setObjectName(QStringLiteral("abortButton"));
    auto *refreshButton = new QPushButton(tr("Refresh"), this);
    auto *closeButton = new QPushButton(tr("Close"), this);

    auto *actionRow = new QHBoxLayout();
    actionRow->addWidget(m_stageButton);
    actionRow->addWidget(m_unstageButton);
    actionRow->addWidget(m_resolveButton);
    actionRow->addWidget(m_mergetoolButton);
    actionRow->addWidget(m_tortoisemergeButton);
    actionRow->addStretch(1);
    root->addLayout(actionRow);

    auto *buttonRow = new QHBoxLayout();
    buttonRow->addWidget(m_abortButton);
    buttonRow->addStretch(1);
    buttonRow->addWidget(refreshButton);
    buttonRow->addWidget(closeButton);
    root->addLayout(buttonRow);

    connect(m_stageButton, &QPushButton::clicked, this, &ResolveDialog::onStageClicked);
    connect(m_unstageButton, &QPushButton::clicked, this, &ResolveDialog::onUnstageClicked);
    connect(m_resolveButton, &QPushButton::clicked, this, &ResolveDialog::onMarkResolvedClicked);
    connect(m_mergetoolButton, &QPushButton::clicked, this, &ResolveDialog::onMergetoolClicked);
    connect(m_tortoisemergeButton, &QPushButton::clicked, this, &ResolveDialog::onTortoiseMergeClicked);
    connect(m_abortButton, &QPushButton::clicked, this, &ResolveDialog::onAbortMergeClicked);
    connect(refreshButton, &QPushButton::clicked, this, &ResolveDialog::refresh);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_git, &GitService::asyncFinished, this, &ResolveDialog::onAsyncFinished);

    refresh();
}

void ResolveDialog::refresh()
{
    bool ok = false;
    QString error;
    const QList<GitService::StatusEntry> unmerged = m_git->unmergedFiles(&ok, &error);
    if (!ok) {
        m_statusLabel->setText(tr("git status failed: %1").arg(error));
        m_conflictsTable->setRowCount(0);
    } else {
        m_conflictsTable->setRowCount(unmerged.size());
        for (int row = 0; row < unmerged.size(); ++row) {
            m_conflictsTable->setItem(row, 0, new QTableWidgetItem(unmerged.at(row).path));
            m_conflictsTable->setItem(row, 1, new QTableWidgetItem(unmerged.at(row).xyString()));
        }
        if (!unmerged.isEmpty() && !m_conflictsTable->currentIndex().isValid())
            m_conflictsTable->selectRow(0);
    }

    const bool hasSelection = !m_conflictsTable->selectedItems().isEmpty();
    m_stageButton->setEnabled(hasSelection);
    m_unstageButton->setEnabled(hasSelection);
    m_resolveButton->setEnabled(hasSelection);
    m_mergetoolButton->setEnabled(hasSelection);
    m_tortoisemergeButton->setEnabled(hasSelection);
    m_abortButton->setEnabled(m_git->mergeInProgress());

    if (ok)
        m_statusLabel->setText(m_conflictsTable->rowCount() == 0
            ? tr("No conflicts - the working tree is merged.")
            : tr("%1 conflicted path(s).").arg(m_conflictsTable->rowCount()));
}

QString ResolveDialog::selectedPath() const
{
    const int row = m_conflictsTable->currentRow();
    if (row < 0)
        return QString();
    const QTableWidgetItem *item = m_conflictsTable->item(row, 0);
    return item ? item->text() : QString();
}

void ResolveDialog::onStageClicked()
{
    const QString path = selectedPath();
    if (path.isEmpty())
        return;
    const GitService::Result r = m_git->stage(path);
    if (!r.ok())
        QMessageBox::critical(this, tr("Stage failed"), r.combinedError());
    refresh();
}

void ResolveDialog::onUnstageClicked()
{
    const QString path = selectedPath();
    if (path.isEmpty())
        return;
    const GitService::Result r = m_git->unstage(path);
    if (!r.ok())
        QMessageBox::critical(this, tr("Unstage failed"), r.combinedError());
    refresh();
}

void ResolveDialog::onMarkResolvedClicked()
{
    const QString path = selectedPath();
    if (path.isEmpty())
        return;
    const GitService::Result r = m_git->stage(path);
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Mark resolved failed"), r.combinedError());
    } else {
        m_statusLabel->setText(tr("Marked '%1' resolved (staged).").arg(path));
    }
    refresh();
}

void ResolveDialog::onMergetoolClicked()
{
    const QString path = selectedPath();
    if (path.isEmpty() || m_git->isAsyncRunning())
        return;
    m_statusLabel->setText(tr("Running merge tool for '%1'...").arg(path));
    m_git->mergetoolAsync(path);
}

void ResolveDialog::onTortoiseMergeClicked()
{
    const QString path = selectedPath();
    if (path.isEmpty())
        return;

    ToolLauncher::Launch launch;
    QString error;
    if (!ToolLauncher::prepareMerge(m_git, path, &launch, &error)) {
        m_statusLabel->setText(error);
        QMessageBox::critical(this, tr("TortoiseMerge could not be opened"), error);
        return;
    }
    if (!ToolLauncher::startDetached(launch)) {
        error = ToolLauncher::missingToolMessage(QStringLiteral("tortoisemerge"));
        m_statusLabel->setText(error);
        QMessageBox::critical(this, tr("TortoiseMerge could not be opened"), error);
        return;
    }
    m_statusLabel->setText(tr("Opened '%1' in TortoiseMerge. Save the resolution, then mark the path resolved.").arg(path));
}

void ResolveDialog::onAbortMergeClicked()
{
    const GitService::Result r = m_git->mergeAbort();
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Abort merge failed"), r.combinedError());
    } else {
        m_statusLabel->setText(tr("Merge aborted; the working tree was restored."));
    }
    refresh();
}

void ResolveDialog::onAsyncFinished(const GitService::Result &result)
{
    if (result.ok())
        m_statusLabel->setText(tr("Merge tool finished."));
    else
        m_statusLabel->setText(tr("Merge tool failed (exit code %1).").arg(result.exitCode));
    refresh();
}
