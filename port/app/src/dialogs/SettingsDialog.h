#pragma once

#include <QDialog>
#include <QList>

#include "gitservice.h"
#include "hookscatalog.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

// Settings dialog: a General tab editing user.name / user.email plus the
// language picker, an "External tools" tab editing the diff/merge tool
// configuration (diff.tool, difftool.*, merge.tool, mergetool.*), a
// "Hooks" tab enumerating the repository's hook scripts with a read-only
// content view, and an Advanced tab with a searchable table of all git
// config entries (mirrors the upstream TortoiseGit settings, git-config
// part).
class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(GitService *git, QWidget *parent = nullptr);

    // Reload all values from git config.
    void refresh();

    // Writes the External tools tab to git config and validates it with a
    // config read-back (round-trip). Public so the tests can drive it.
    void saveExternalTools();

private slots:
    void onSaveGeneralClicked();
    void onEditSelectedClicked();
    void onFilterChanged(const QString &text);
    void onDiffToolChanged(const QString &text);
    void onMergeToolChanged(const QString &text);
    void onHooksSelectionChanged();
    void onOpenHookClicked();

private:
    void applyFilter(const QString &text);
    void refreshExternalTools();
    void refreshToolFields(QLineEdit *toolEdit, QLineEdit *pathEdit, QLineEdit *cmdEdit,
                          const QString &toolKind);
    void refreshLanguageCombo();
    void refreshHooks();
    void showHookContent(int row);

    GitService *m_git;
    QLineEdit *m_nameEdit;
    QLineEdit *m_emailEdit;
    QComboBox *m_languageCombo;
    QLineEdit *m_searchEdit;
    QTableWidget *m_configTable;
    QLabel *m_statusLabel;
    QList<GitService::ConfigEntry> m_configEntries;

    // External tools tab
    QLineEdit *m_diffToolEdit;
    QLineEdit *m_difftoolPathEdit;
    QLineEdit *m_difftoolCmdEdit;
    QLineEdit *m_mergeToolEdit;
    QLineEdit *m_mergetoolPathEdit;
    QLineEdit *m_mergetoolCmdEdit;
    QCheckBox *m_keepBackupCheck;

    // Hooks tab
    QTableWidget *m_hooksTable;
    QPlainTextEdit *m_hooksView;
    QPushButton *m_openHookButton;
    QLabel *m_hooksStatusLabel;
    QList<HookInfo> m_hooks;
};
