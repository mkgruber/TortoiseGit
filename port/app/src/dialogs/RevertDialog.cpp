#include "dialogs/RevertDialog.h"

#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include "gitservice.h"

RevertDialog::RevertDialog(GitService *git, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("revertDialog"));
    setWindowTitle(tr("TortoiseGit - Revert (%1)").arg(git->workDir()));
    resize(700, 420);

    auto *root = new QVBoxLayout(this);

    auto *sourceRow = new QHBoxLayout();
    sourceRow->addWidget(new QLabel(tr("Restore selected paths from:"), this));
    m_sourceEdit = new QLineEdit(this);
    m_sourceEdit->setObjectName(QStringLiteral("sourceEdit"));
    m_sourceEdit->setText(QStringLiteral("HEAD"));
    sourceRow->addWidget(m_sourceEdit, 1);
    root->addLayout(sourceRow);

    m_pathsTable = new QTableWidget(this);
    m_pathsTable->setObjectName(QStringLiteral("pathsTable"));
    m_pathsTable->setColumnCount(2);
    m_pathsTable->setHorizontalHeaderLabels({tr("Path"), tr("Status")});
    m_pathsTable->horizontalHeader()->setStretchLastSection(true);
    m_pathsTable->verticalHeader()->hide();
    m_pathsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_pathsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    root->addWidget(m_pathsTable, 1);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    root->addWidget(m_statusLabel);

    auto *refreshButton = new QPushButton(tr("Refresh"), this);
    refreshButton->setObjectName(QStringLiteral("refreshButton"));
    m_revertButton = new QPushButton(tr("Revert"), this);
    m_revertButton->setObjectName(QStringLiteral("revertButton"));
    auto *closeButton = new QPushButton(tr("Close"), this);
    auto *buttonRow = new QHBoxLayout();
    buttonRow->addStretch(1);
    buttonRow->addWidget(refreshButton);
    buttonRow->addWidget(m_revertButton);
    buttonRow->addWidget(closeButton);
    root->addLayout(buttonRow);

    connect(refreshButton, &QPushButton::clicked, this, &RevertDialog::refresh);
    connect(m_revertButton, &QPushButton::clicked, this, &RevertDialog::onRevertClicked);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);

    refresh();
}

void RevertDialog::refresh()
{
    refreshTable();
    m_revertButton->setEnabled(m_pathsTable->rowCount() > 0);
}

void RevertDialog::refreshTable()
{
    bool ok = false;
    QString error;
    const QList<GitService::StatusEntry> entries = m_git->status(&ok, &error);
    if (!ok) {
        m_statusLabel->setText(tr("git status failed: %1").arg(error));
        m_pathsTable->setRowCount(0);
        return;
    }

    m_pathsTable->setRowCount(0);
    for (const GitService::StatusEntry &entry : entries) {
        // Reverting makes sense for tracked changes; untracked files are the
        // Cleanup dialog's job.
        if (entry.untracked())
            continue;
        const int row = m_pathsTable->rowCount();
        m_pathsTable->insertRow(row);
        auto *pathItem = new QTableWidgetItem(entry.path);
        pathItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        pathItem->setCheckState(Qt::Checked);
        m_pathsTable->setItem(row, 0, pathItem);
        m_pathsTable->setItem(row, 1, new QTableWidgetItem(entry.statusText()));
    }
    if (m_pathsTable->rowCount() == 0)
        m_statusLabel->setText(tr("No tracked changes to revert."));
    else
        m_statusLabel->setText(tr("%1 changed path(s) listed; the checked paths are reverted.")
                                   .arg(m_pathsTable->rowCount()));
}

void RevertDialog::onRevertClicked()
{
    QStringList paths;
    for (int row = 0; row < m_pathsTable->rowCount(); ++row) {
        const QTableWidgetItem *item = m_pathsTable->item(row, 0);
        if (item && item->checkState() == Qt::Checked)
            paths.append(item->text());
    }
    if (paths.isEmpty()) {
        QMessageBox::information(this, tr("TortoiseGit"), tr("No paths selected."));
        return;
    }

    QString source = m_sourceEdit->text().trimmed();
    if (source.compare(QLatin1String("HEAD"), Qt::CaseInsensitive) == 0)
        source.clear();
    const GitService::Result r = m_git->revertPaths(paths, source);
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Revert failed"), r.combinedError());
        return;
    }
    refresh();
    m_statusLabel->setText(tr("Reverted %1 path(s).").arg(paths.size()));
}
