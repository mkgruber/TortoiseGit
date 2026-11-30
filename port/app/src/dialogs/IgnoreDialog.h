#pragma once

#include <QDialog>

class GitService;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QRadioButton;

// Ignore dialog: pattern editor with a live preview of the untracked paths it
// would cover, choosing the target file (.gitignore vs .git/info/exclude)
// and appending the pattern. The pattern is prefilled from the CLI
// (--pattern) or from the Commit dialog context menu.
class IgnoreDialog : public QDialog
{
    Q_OBJECT

public:
    explicit IgnoreDialog(GitService *git, const QString &patternPrefill = QString(),
                          QWidget *parent = nullptr);

    // "file.ext" -> "/file.ext" (anchored), "dir/x" -> "/dir/x"; extension
    // patterns like "*.txt" are used verbatim. Also used by the Commit
    // dialog context menu.
    static QString patternForPath(const QString &path, bool byExtension);

    bool repoTargetSelected() const;

private slots:
    void onPatternChanged(const QString &text);
    void onIgnoreClicked();

private:
    void refreshPreview(const QString &pattern);

    GitService *m_git;
    QLineEdit *m_patternEdit;
    QRadioButton *m_repoRadio;
    QRadioButton *m_localRadio;
    QListWidget *m_previewList;
    QLabel *m_previewLabel;
    QPushButton *m_ignoreButton;
    QLabel *m_statusLabel;
};
