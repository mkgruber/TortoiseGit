#include "dialogs/CleanupDialog.h"

#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "gitservice.h"

namespace
{

constexpr int KindRole = Qt::UserRole;   // GitService::CleanItem::Kind of the children

} // namespace

CleanupDialog::CleanupDialog(GitService *git, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("cleanupDialog"));
    setWindowTitle(tr("TortoiseGit - Cleanup (%1)").arg(git->workDir()));
    resize(640, 460);

    auto *root = new QVBoxLayout(this);

    m_tree = new QTreeWidget(this);
    m_tree->setObjectName(QStringLiteral("cleanTree"));
    m_tree->setHeaderLabels({tr("Path")});
    m_tree->header()->setStretchLastSection(true);
    root->addWidget(m_tree, 1);

    auto *hintLabel = new QLabel(
        tr("Preview of what git clean would remove. Check the entries to delete; "
           "directories are removed recursively (like the upstream Cleanup dialog)."), this);
    hintLabel->setObjectName(QStringLiteral("hintLabel"));
    hintLabel->setWordWrap(true);
    root->addWidget(hintLabel);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    root->addWidget(m_statusLabel);

    auto *refreshButton = new QPushButton(tr("Refresh preview"), this);
    refreshButton->setObjectName(QStringLiteral("refreshButton"));
    auto *cleanButton = new QPushButton(tr("Clean"), this);
    cleanButton->setObjectName(QStringLiteral("cleanButton"));
    auto *closeButton = new QPushButton(tr("Close"), this);
    auto *buttonRow = new QHBoxLayout();
    buttonRow->addStretch(1);
    buttonRow->addWidget(refreshButton);
    buttonRow->addWidget(cleanButton);
    buttonRow->addWidget(closeButton);
    root->addLayout(buttonRow);

    connect(refreshButton, &QPushButton::clicked, this, &CleanupDialog::refresh);
    connect(cleanButton, &QPushButton::clicked, this, &CleanupDialog::onCleanClicked);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_tree, &QTreeWidget::itemChanged, this, &CleanupDialog::onGroupToggled);

    refresh();
}

QTreeWidgetItem *CleanupDialog::ensureGroup(const QString &title, int kind)
{
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *existing = m_tree->topLevelItem(i);
        if (existing->data(0, KindRole).toInt() == kind)
            return existing;
    }
    auto *group = new QTreeWidgetItem(m_tree);
    group->setText(0, title);
    group->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
    group->setCheckState(0, Qt::Checked);
    group->setData(0, KindRole, kind);
    m_tree->addTopLevelItem(group);
    return group;
}

void CleanupDialog::refresh()
{
    // itemChanged would fire for every checkbox while rebuilding.
    m_tree->blockSignals(true);
    m_tree->clear();

    bool ok = false;
    QString error;
    const QList<GitService::CleanItem> items = m_git->cleanPreview(&ok, &error);
    if (!ok) {
        m_statusLabel->setText(tr("git clean preview failed: %1").arg(error));
        m_tree->blockSignals(false);
        return;
    }

    const QList<QPair<int, QString>> groups = {
        {GitService::CleanItem::UntrackedFile, tr("Untracked files")},
        {GitService::CleanItem::UntrackedDir, tr("Untracked directories")},
        {GitService::CleanItem::IgnoredEntry, tr("Ignored files")},
    };
    int total = 0;
    for (const auto &group : groups) {
        QTreeWidgetItem *groupItem = nullptr;
        for (const GitService::CleanItem &item : items) {
            if (int(item.kind) != group.first)
                continue;
            if (!groupItem)
                groupItem = ensureGroup(group.second, group.first);
            auto *entry = new QTreeWidgetItem(groupItem);
            entry->setText(0, item.path);
            entry->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            entry->setCheckState(0, Qt::Checked);
            groupItem->addChild(entry);
            ++total;
        }
        if (groupItem)
            groupItem->setExpanded(true);
    }
    m_tree->blockSignals(false);

    if (total == 0)
        m_statusLabel->setText(tr("Nothing to clean - no untracked or ignored paths."));
    else
        m_statusLabel->setText(tr("%1 path(s) would be removed.").arg(total));
}

void CleanupDialog::onGroupToggled(QTreeWidgetItem *item, int column)
{
    if (column != 0 || !item || item->parent())
        return;   // only group items toggle their children

    m_tree->blockSignals(true);
    const Qt::CheckState state = item->checkState(0);
    for (int i = 0; i < item->childCount(); ++i)
        item->child(i)->setCheckState(0, state);
    m_tree->blockSignals(false);
}

void CleanupDialog::onCleanClicked()
{
    QStringList untrackedPaths;
    QStringList ignoredPaths;
    for (int g = 0; g < m_tree->topLevelItemCount(); ++g) {
        const QTreeWidgetItem *group = m_tree->topLevelItem(g);
        const bool ignored = group->data(0, KindRole).toInt() == GitService::CleanItem::IgnoredEntry;
        for (int i = 0; i < group->childCount(); ++i) {
            const QTreeWidgetItem *entry = group->child(i);
            if (entry->checkState(0) != Qt::Checked)
                continue;
            if (ignored)
                ignoredPaths.append(entry->text(0));
            else
                untrackedPaths.append(entry->text(0));
        }
    }
    if (untrackedPaths.isEmpty() && ignoredPaths.isEmpty()) {
        QMessageBox::information(this, tr("TortoiseGit"), tr("No paths selected."));
        return;
    }

    if (QMessageBox::question(this, tr("Cleanup"),
            tr("Remove %1 untracked and %2 ignored path(s)?\n"
               "This cannot be undone.")
                .arg(untrackedPaths.size()).arg(ignoredPaths.size()),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;

    QStringList problems;
    if (!untrackedPaths.isEmpty()) {
        const GitService::Result r = m_git->clean(untrackedPaths, false);
        if (!r.ok())
            problems << r.combinedError();
    }
    if (!ignoredPaths.isEmpty()) {
        const GitService::Result r = m_git->clean(ignoredPaths, true);
        if (!r.ok())
            problems << r.combinedError();
    }

    refresh();
    if (problems.isEmpty())
        m_statusLabel->setText(tr("Cleaned up."));
    else
        m_statusLabel->setText(tr("git clean failed: %1").arg(problems.join(QLatin1String("; "))));
}
