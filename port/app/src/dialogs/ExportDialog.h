#pragma once

#include <QDialog>

#include "gitservice.h"

class GitService;
class QLabel;
class QLineEdit;
class QPushButton;

// Export dialog: revision (default HEAD), format (tar / zip / directory via
// git archive) and target path.
class ExportDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ExportDialog(GitService *git, QWidget *parent = nullptr);

private slots:
    void onBrowseClicked();
    void onExportClicked();

private:
    GitService *m_git;
    QLineEdit *m_revEdit;
    QLineEdit *m_targetEdit;
    QPushButton *m_exportButton;
    QLabel *m_statusLabel;
};
