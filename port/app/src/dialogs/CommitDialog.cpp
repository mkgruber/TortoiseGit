#include "dialogs/CommitDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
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
#include <QTableView>
#include <QVBoxLayout>
#include <QWidget>

#include "gitservice.h"
#include "commithistory.h"
#include "toollauncher.h"
#include "dialogs/IgnoreDialog.h"
#include "models/StatusModel.h"

namespace
{
constexpr int RecentMessageCount = CommitHistory::MaxEntries;
}

CommitDialog::CommitDialog(GitService *git, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("commitDialog"));
    setWindowTitle(tr("TortoiseGit - Commit (%1)").arg(git->workDir()));
    resize(1000, 600);

    m_model = new StatusModel(git, this);

    m_fileTable = new QTableView(this);
    m_fileTable->setObjectName(QStringLiteral("fileTable"));
    m_fileTable->setModel(m_model);
    m_fileTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_fileTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_fileTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_fileTable->horizontalHeader()->setStretchLastSection(true);
    m_fileTable->verticalHeader()->hide();
    m_fileTable->setContextMenuPolicy(Qt::CustomContextMenu);

    m_diffView = new QPlainTextEdit(this);
    m_diffView->setObjectName(QStringLiteral("diffView"));
    m_diffView->setReadOnly(true);
    m_diffView->setFont(QFont(QStringLiteral("monospace")));
    m_diffView->setPlaceholderText(tr("Select a file to see its diff"));

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(m_fileTable);
    splitter->addWidget(m_diffView);
    splitter->setStretchFactor(0, 4);
    splitter->setStretchFactor(1, 6);

    m_recentCombo = new QComboBox(this);
    m_recentCombo->setObjectName(QStringLiteral("recentCombo"));

    m_messageEdit = new QPlainTextEdit(this);
    m_messageEdit->setObjectName(QStringLiteral("messageEdit"));
    m_messageEdit->setPlaceholderText(tr("Commit message"));
    m_messageEdit->setTabChangesFocus(true);

    m_amendCheck = new QCheckBox(tr("Amend last commit"), this);
    m_amendCheck->setObjectName(QStringLiteral("amendCheck"));
    m_amendCheck->setEnabled(!git->headSha().isEmpty());

    m_commitButton = new QPushButton(tr("Commit"), this);
    m_commitButton->setObjectName(QStringLiteral("commitButton"));
    m_commitButton->setEnabled(false);

    m_refreshButton = new QPushButton(tr("Refresh"), this);
    m_refreshButton->setObjectName(QStringLiteral("refreshButton"));

    auto *closeButton = new QPushButton(tr("Close"), this);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));

    auto *root = new QVBoxLayout(this);
    root->addWidget(m_statusLabel);
    root->addWidget(splitter, 1);

    auto *recentRow = new QHBoxLayout();
    recentRow->addWidget(new QLabel(tr("Recent messages:"), this));
    recentRow->addWidget(m_recentCombo, 1);
    root->addLayout(recentRow);

    root->addWidget(m_messageEdit);

    // --- Bug-ID (bugtraq) row below the message editor (Wave C)
    m_bugtraq = BugTraqConfig::fromGit(*m_git);
    m_bugtraqBox = new QWidget(this);
    m_bugtraqBox->setObjectName(QStringLiteral("bugtraqBox"));
    auto *bugtraqRow = new QHBoxLayout(m_bugtraqBox);
    m_bugIdLabel = new QLabel(m_bugtraqBox);
    m_bugIdLabel->setObjectName(QStringLiteral("bugIdLabel"));
    m_bugIdLabel->setTextFormat(Qt::RichText);
    // QLabel's openExternalLinks dispatches through QDesktopServices, i.e.
    // xdg-open on Linux — exactly the "open in browser" upstream offers.
    m_bugIdLabel->setOpenExternalLinks(true);
    m_bugUrlLabel = new QLabel(m_bugtraqBox);
    m_bugUrlLabel->setObjectName(QStringLiteral("bugUrlLabel"));
    m_bugUrlLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_insertBugIdButton = new QPushButton(tr("Insert bug ID..."), m_bugtraqBox);
    m_insertBugIdButton->setObjectName(QStringLiteral("insertBugIdButton"));
    bugtraqRow->addWidget(m_bugIdLabel);
    bugtraqRow->addWidget(m_bugUrlLabel, 1);
    bugtraqRow->addWidget(m_insertBugIdButton);
    root->addWidget(m_bugtraqBox);

    auto *buttonRow = new QHBoxLayout();
    buttonRow->addWidget(m_amendCheck);
    buttonRow->addStretch(1);
    buttonRow->addWidget(m_refreshButton);
    buttonRow->addWidget(m_commitButton);
    buttonRow->addWidget(closeButton);
    root->addLayout(buttonRow);

    connect(m_refreshButton, &QPushButton::clicked, this, &CommitDialog::refreshStatus);
    connect(m_commitButton, &QPushButton::clicked, this, &CommitDialog::onCommitClicked);
    connect(m_amendCheck, &QCheckBox::toggled, this, &CommitDialog::onAmendToggled);
    connect(m_recentCombo, QOverload<int>::of(&QComboBox::activated), this, &CommitDialog::onRecentMessageChosen);
    connect(m_messageEdit, &QPlainTextEdit::textChanged, this, [this]() {
        m_commitButton->setEnabled(!m_messageEdit->toPlainText().trimmed().isEmpty());
        updateBugIds();
    });
    connect(m_insertBugIdButton, &QPushButton::clicked, this, &CommitDialog::onInsertBugIdClicked);
    connect(m_fileTable->selectionModel(), &QItemSelectionModel::selectionChanged, this, &CommitDialog::updateDiff);
    connect(m_fileTable, &QTableView::customContextMenuRequested, this, &CommitDialog::onFileContextMenu);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);

    loadRecentMessages();

    // Restore the last commit message like the upstream CommitDlg (which
    // pre-fills from .git/COMMIT_EDITMSG so an aborted message survives).
    const QString last = m_git->lastCommitMessage().trimmed();
    if (!last.isEmpty())
        m_messageEdit->setPlainText(last);

    refreshStatus();
    updateDiff();
    updateBugIds();
}

void CommitDialog::refreshStatus()
{
    if (!m_model->refresh()) {
        m_statusLabel->setText(tr("git status failed: %1").arg(m_model->errorString()));
        return;
    }
    const int rows = m_model->rowCount();
    if (rows == 0)
        m_statusLabel->setText(tr("No changes - working tree clean"));
    else
        m_statusLabel->setText(tr("%1 change(s), %2 staged").arg(rows).arg(m_model->stagedCount()));
    m_amendCheck->setEnabled(!m_git->headSha().isEmpty());
    // Keep a selection so the diff pane shows something (mirrors the upstream
    // CommitDlg which selects the first entry after a refresh).
    if (m_model->rowCount() > 0 && !m_fileTable->currentIndex().isValid())
        m_fileTable->selectRow(0);
    updateDiff();
}

void CommitDialog::updateDiff()
{
    const QModelIndex index = m_fileTable->currentIndex();
    if (!index.isValid()) {
        m_diffView->setPlainText(QString());
        return;
    }
    const GitService::StatusEntry e = m_model->entry(index.row());

    if (e.untracked()) {
        // Untracked files are not in the index; diff against the empty file so
        // the user sees the content that would be added (exit code 1 == differs).
        const GitService::Result r = GitService::runIn(m_git->workDir(),
            {QStringLiteral("diff"), QStringLiteral("--no-color"), QStringLiteral("--no-index"),
             QStringLiteral("--"), QStringLiteral("/dev/null"), e.path});
        if (r.ok() || r.exitCode == 1)
            m_diffView->setPlainText(r.stdOut);
        else
            m_diffView->setPlainText(tr("(untracked file, no diff available)"));
        return;
    }

    QStringList args{QStringLiteral("diff"), QStringLiteral("--no-color")};
    // Show what is staged when the index is the only thing that changed;
    // otherwise show the work tree changes.
    if (e.staged() && !e.hasWorktreeChanges())
        args << QStringLiteral("--cached");
    args << QStringLiteral("--") << e.path;

    const GitService::Result r = m_git->run(args);
    if (r.ok())
        m_diffView->setPlainText(r.stdOut);
    else
        m_diffView->setPlainText(r.combinedError());
}

void CommitDialog::onCommitClicked()
{
    const QString message = m_messageEdit->toPlainText().trimmed();
    if (message.isEmpty()) {
        QMessageBox::warning(this, tr("TortoiseGit"), tr("Please enter a commit message."));
        return;
    }

    QString newSha;
    const GitService::Result r = m_git->commit(message, m_amendCheck->isChecked(), &newSha);
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Commit failed"), r.combinedError());
        return;
    }

    appendRecentMessage(message);
    m_messageEdit->clear();
    m_amendCheck->setChecked(false);
    refreshStatus();
    m_statusLabel->setText(tr("Committed %1").arg(newSha.left(8)));
}

void CommitDialog::onAmendToggled(bool checked)
{
    if (checked) {
        const QString last = m_git->lastCommitMessage();
        if (!last.isEmpty())
            m_messageEdit->setPlainText(last);
    }
}

void CommitDialog::onRecentMessageChosen(int index)
{
    if (index < 0 || index >= m_recentCombo->count())
        return;
    m_messageEdit->setPlainText(m_recentCombo->itemText(index));
}

void CommitDialog::loadRecentMessages()
{
    const QStringList history = CommitHistory::load();
    m_recentCombo->blockSignals(true);
    m_recentCombo->clear();
    m_recentCombo->addItems(history);
    if (!history.isEmpty())
        m_recentCombo->setCurrentIndex(0);
    m_recentCombo->blockSignals(false);
}

void CommitDialog::appendRecentMessage(const QString &message)
{
    CommitHistory::append(message);
    loadRecentMessages();
}

GitService::StatusEntry CommitDialog::selectedEntry() const
{
    const QModelIndex index = m_fileTable->currentIndex();
    if (!index.isValid() || !m_model)
        return GitService::StatusEntry();
    return m_model->entry(index.row());
}

void CommitDialog::onFileContextMenu(const QPoint &pos)
{
    const QModelIndex index = m_fileTable->indexAt(pos);
    if (!index.isValid())
        return;
    m_fileTable->setCurrentIndex(index);
    const GitService::StatusEntry entry = selectedEntry();

    QMenu menu(this);
    menu.addAction(tr("Ignore '%1'").arg(entry.path), this, &CommitDialog::onIgnoreSelectedFile);
    menu.addAction(tr("Ignore '%1' locally (.git/info/exclude)").arg(entry.path),
                   this, &CommitDialog::onIgnoreSelectedLocally);
    menu.addAction(tr("Ignore files with this extension..."), this, &CommitDialog::onIgnoreByExtension);
    menu.addSeparator();
    menu.addAction(tr("View diff in TortoiseUDiff"), this, &CommitDialog::onViewDiffInUdiff);
    if (ToolLauncher::isImageFile(entry.path) && !entry.untracked()
        && m_git->fileExistsInRevision(QStringLiteral("HEAD"), entry.path))
        menu.addAction(tr("Compare images"), this, &CommitDialog::onCompareImages);
    menu.exec(m_fileTable->viewport()->mapToGlobal(pos));
}

void CommitDialog::runIgnore(const QString &pattern, bool localOnly)
{
    if (pattern.trimmed().isEmpty())
        return;
    const GitService::Result r = m_git->ignore(pattern, localOnly
        ? GitService::IgnoreTarget::LocalOnly : GitService::IgnoreTarget::Repo);
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Ignore failed"), r.combinedError());
        return;
    }
    refreshStatus();
    m_statusLabel->setText(tr("Added '%1' to %2.").arg(pattern.trimmed(),
        localOnly ? QStringLiteral(".git/info/exclude") : QStringLiteral(".gitignore")));
}

void CommitDialog::onIgnoreSelectedFile()
{
    const QString path = selectedEntry().path;
    if (path.isEmpty())
        return;
    runIgnore(IgnoreDialog::patternForPath(path, false), false);
}

void CommitDialog::onIgnoreSelectedLocally()
{
    const QString path = selectedEntry().path;
    if (path.isEmpty())
        return;
    runIgnore(IgnoreDialog::patternForPath(path, false), true);
}

void CommitDialog::onIgnoreByExtension()
{
    const QString path = selectedEntry().path;
    if (path.isEmpty())
        return;
    const QString pattern = IgnoreDialog::patternForPath(path, true);
    if (pattern.isEmpty()) {
        QMessageBox::information(this, tr("TortoiseGit"),
                                 tr("'%1' has no file extension to ignore.").arg(path));
        return;
    }
    IgnoreDialog dialog(m_git, pattern, this);
    dialog.exec();
    refreshStatus();
}

void CommitDialog::showDiffInUdiff(const QString &diff, const QString &context)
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

void CommitDialog::onViewDiffInUdiff()
{
    const GitService::StatusEntry entry = selectedEntry();
    if (entry.path.isEmpty())
        return;

    // "Staged or unstaged per current toggle": the staged checkbox of the
    // row mirrors the index state, so a checked row shows the staged diff
    // (--cached) and an unchecked one the work-tree diff.
    const bool staged = entry.staged();
    bool ok = false;
    QString error;
    const QString diff = m_git->pathDiff(entry.path, staged, &ok, &error);
    if (!ok) {
        QMessageBox::critical(this, tr("View diff"), error);
        return;
    }
    showDiffInUdiff(diff, tr("%1 (%2)")
                              .arg(entry.path,
                                   staged ? tr("staged") : tr("unstaged")));
}

void CommitDialog::onCompareImages()
{
    const GitService::StatusEntry entry = selectedEntry();
    if (entry.path.isEmpty() || !ToolLauncher::isImageFile(entry.path))
        return;

    // tortoiseidiff <head> <worktree>: the HEAD version is extracted into a
    // temp file (the work-tree file is compared against it as-is).
    QString error;
    const QString headFile = ToolLauncher::writeRevisionTempFile(
        m_git, QStringLiteral("HEAD"), entry.path, &error);
    if (headFile.isEmpty()) {
        QMessageBox::critical(this, tr("Compare images"), error);
        return;
    }
    const QString worktreeFile = QDir(m_git->workDir()).filePath(entry.path);
    const ToolLauncher::Launch launch = ToolLauncher::idiff(m_git->workDir(), headFile, worktreeFile);
    if (!ToolLauncher::startDetached(launch)) {
        QMessageBox::warning(this, tr("Compare images"),
                             ToolLauncher::missingToolMessage(QStringLiteral("tortoiseidiff")));
        return;
    }
    m_statusLabel->setText(tr("Comparing %1 (HEAD vs working tree) in TortoiseIDiff.")
                               .arg(entry.path));
}

// ---- Bug-ID (bugtraq) row ---------------------------------------------------

void CommitDialog::updateBugIds()
{
    // Hidden when unconfigured (upstream hides the bug-ID area without a
    // provider, too); live otherwise — every keystroke re-runs the match.
    m_bugtraqBox->setVisible(m_bugtraq.configured());
    if (!m_bugtraq.configured())
        return;

    const QStringList ids = m_bugtraq.findBugIds(m_messageEdit->toPlainText());
    QStringList links;
    links.reserve(ids.size());
    for (const QString &id : ids)
        links << QStringLiteral("<a href=\"%1\">%2</a>")
                     .arg(m_bugtraq.resolvedUrl(id).toHtmlEscaped(),
                          id.toHtmlEscaped());
    m_bugIdLabel->setText(tr("Bug IDs: %1")
                              .arg(links.isEmpty() ? QStringLiteral("&mdash;")
                                                    : links.join(QLatin1Char(' '))));

    // Resolved URL preview for the first matched ID (the template itself
    // while no ID is in the message yet, so the user sees where links go).
    m_bugUrlLabel->setText(ids.isEmpty()
                               ? m_bugtraq.url()
                               : m_bugtraq.resolvedUrl(ids.first()));
}

void CommitDialog::onInsertBugIdClicked()
{
    bool accepted = false;
    const QString id = QInputDialog::getText(
        this, tr("Insert bug ID"),
        tr("Bug ID to append to the commit message:"), QLineEdit::Normal,
        QString(), &accepted);
    if (!accepted)
        return;
    appendBugId(id);
}

void CommitDialog::appendBugId(const QString &bugId)
{
    const QString id = bugId.trimmed();
    if (id.isEmpty())
        return;
    QString message = m_messageEdit->toPlainText();
    if (!message.isEmpty())
        message += QLatin1Char('\n');
    m_messageEdit->setPlainText(message + id);
}
