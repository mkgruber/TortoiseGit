#pragma once

#include <QDialog>
#include <QList>

#include "gitservice.h"

class QLabel;
class QLineEdit;
class QTableWidget;

// Settings dialog: a General tab editing user.name / user.email and an
// Advanced tab with a searchable table of all git config entries
// (mirrors the upstream TortoiseGit settings, git-config part).
class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(GitService *git, QWidget *parent = nullptr);

    // Reload all values from git config.
    void refresh();

private slots:
    void onSaveGeneralClicked();
    void onEditSelectedClicked();
    void onFilterChanged(const QString &text);

private:
    void applyFilter(const QString &text);

    GitService *m_git;
    QLineEdit *m_nameEdit;
    QLineEdit *m_emailEdit;
    QLineEdit *m_searchEdit;
    QTableWidget *m_configTable;
    QLabel *m_statusLabel;
    QList<GitService::ConfigEntry> m_configEntries;
};
