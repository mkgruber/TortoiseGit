#include "dialogs/ConflictListDialog.h"

#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

#include "ResolveDialog.h"
#include "gitservice.h"

ConflictListDialog::ConflictListDialog(GitService *git, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("conflictListDialog"));
    setWindowTitle(tr("TortoiseGit - Conflicts (%1)").arg(git->workDir()));
    resize(560, 360);

    auto *root = new QVBoxLayout(this);

    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("conflictList"));
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    root->addWidget(m_list, 1);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    root->addWidget(m_statusLabel);

    m_resolveButton = new QPushButton(tr("Open Resolve dialog..."), this);
    m_resolveButton->setObjectName(QStringLiteral("resolveButton"));
    auto *closeButton = new QPushButton(tr("Close"), this);
    auto *buttonRow = new QHBoxLayout();
    buttonRow->addStretch(1);
    buttonRow->addWidget(m_resolveButton);
    buttonRow->addWidget(closeButton);
    root->addLayout(buttonRow);

    connect(m_resolveButton, &QPushButton::clicked, this, &ConflictListDialog::onOpenResolveClicked);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);

    refresh();
}

void ConflictListDialog::refresh()
{
    m_list->clear();
    bool ok = false;
    QString error;
    const QList<GitService::StatusEntry> unmerged = m_git->unmergedFiles(&ok, &error);
    if (!ok) {
        m_statusLabel->setText(tr("git status failed: %1").arg(error));
        return;
    }
    for (const GitService::StatusEntry &entry : unmerged)
        m_list->addItem(entry.path);
    m_statusLabel->setText(unmerged.isEmpty()
        ? tr("No conflicts.")
        : tr("%1 conflicted path(s). Resolve them with the Resolve dialog "
             "(stage the file or run the configured merge tool).").arg(unmerged.size()));
}

void ConflictListDialog::onOpenResolveClicked()
{
    ResolveDialog dialog(m_git, this);
    dialog.exec();
    refresh();
}
