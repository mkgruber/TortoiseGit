#include "dialogs/IgnoreDialog.h"

#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

#include "gitservice.h"

QString IgnoreDialog::patternForPath(const QString &path, bool byExtension)
{
    const QString clean = path.trimmed();
    if (clean.isEmpty())
        return QString();
    if (byExtension) {
        const QString suffix = QFileInfo(clean).suffix();
        return suffix.isEmpty() ? QString() : QStringLiteral("*.%1").arg(suffix);
    }
    // Anchor concrete paths at the repository root, like the upstream
    // ignore-from-selection does.
    return clean.startsWith(QLatin1Char('/')) ? clean : QStringLiteral("/") + clean;
}

IgnoreDialog::IgnoreDialog(GitService *git, const QString &patternPrefill, QWidget *parent)
    : QDialog(parent), m_git(git)
{
    setObjectName(QStringLiteral("ignoreDialog"));
    setWindowTitle(tr("TortoiseGit - Ignore (%1)").arg(git->workDir()));
    resize(560, 420);

    auto *root = new QVBoxLayout(this);

    auto *patternRow = new QHBoxLayout();
    patternRow->addWidget(new QLabel(tr("Pattern:"), this));
    m_patternEdit = new QLineEdit(this);
    m_patternEdit->setObjectName(QStringLiteral("patternEdit"));
    m_patternEdit->setText(patternPrefill);
    m_patternEdit->setPlaceholderText(tr("e.g. *.o, build/, /specific-file"));
    patternRow->addWidget(m_patternEdit, 1);
    root->addLayout(patternRow);

    auto *targetBox = new QGroupBox(tr("Write the pattern to"), this);
    targetBox->setObjectName(QStringLiteral("targetBox"));
    auto *targetRow = new QHBoxLayout(targetBox);
    m_repoRadio = new QRadioButton(tr(".gitignore (shared with the repository)"), targetBox);
    m_repoRadio->setObjectName(QStringLiteral("repoRadio"));
    m_localRadio = new QRadioButton(tr(".git/info/exclude (local only)"), targetBox);
    m_localRadio->setObjectName(QStringLiteral("localRadio"));
    m_repoRadio->setChecked(true);
    targetRow->addWidget(m_repoRadio);
    targetRow->addWidget(m_localRadio);
    root->addWidget(targetBox);

    m_previewLabel = new QLabel(tr("Untracked paths this pattern would cover:"), this);
    m_previewLabel->setObjectName(QStringLiteral("previewLabel"));
    root->addWidget(m_previewLabel);
    m_previewList = new QListWidget(this);
    m_previewList->setObjectName(QStringLiteral("previewList"));
    root->addWidget(m_previewList, 1);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    root->addWidget(m_statusLabel);

    m_ignoreButton = new QPushButton(tr("Ignore"), this);
    m_ignoreButton->setObjectName(QStringLiteral("ignoreButton"));
    auto *closeButton = new QPushButton(tr("Close"), this);
    auto *buttonRow = new QHBoxLayout();
    buttonRow->addStretch(1);
    buttonRow->addWidget(m_ignoreButton);
    buttonRow->addWidget(closeButton);
    root->addLayout(buttonRow);

    connect(m_patternEdit, &QLineEdit::textChanged, this, &IgnoreDialog::onPatternChanged);
    connect(m_ignoreButton, &QPushButton::clicked, this, &IgnoreDialog::onIgnoreClicked);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);

    refreshPreview(m_patternEdit->text());
}

bool IgnoreDialog::repoTargetSelected() const
{
    return m_repoRadio->isChecked();
}

void IgnoreDialog::onPatternChanged(const QString &text)
{
    refreshPreview(text);
}

void IgnoreDialog::refreshPreview(const QString &pattern)
{
    m_previewList->clear();
    const QString trimmed = pattern.trimmed();
    if (trimmed.isEmpty()) {
        m_previewLabel->setText(tr("Untracked paths this pattern would cover:"));
        return;
    }
    bool ok = false;
    QString error;
    const QList<GitService::StatusEntry> entries = m_git->status(&ok, &error);
    if (!ok) {
        m_previewLabel->setText(tr("git status failed: %1").arg(error));
        return;
    }
    int matches = 0;
    for (const GitService::StatusEntry &entry : entries) {
        if (!entry.untracked())
            continue;
        if (GitService::patternMatchesPath(trimmed, entry.path)) {
            m_previewList->addItem(entry.path);
            ++matches;
        }
    }
    m_previewLabel->setText(matches == 0
        ? tr("No untracked path matches the pattern.")
        : tr("Untracked paths this pattern would cover (%1):").arg(matches));
}

void IgnoreDialog::onIgnoreClicked()
{
    const QString pattern = m_patternEdit->text().trimmed();
    if (pattern.isEmpty()) {
        QMessageBox::information(this, tr("TortoiseGit"), tr("Please enter an ignore pattern."));
        return;
    }
    const GitService::Result r = m_git->ignore(pattern,
        m_repoRadio->isChecked() ? GitService::IgnoreTarget::Repo
                                 : GitService::IgnoreTarget::LocalOnly);
    if (!r.ok()) {
        QMessageBox::critical(this, tr("Ignore failed"), r.combinedError());
        return;
    }
    refreshPreview(pattern);
    m_statusLabel->setText(tr("Added '%1' to %2.").arg(pattern,
        m_repoRadio->isChecked() ? QStringLiteral(".gitignore")
                                 : QStringLiteral(".git/info/exclude")));
}
