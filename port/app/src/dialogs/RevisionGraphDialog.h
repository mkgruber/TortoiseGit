#pragma once

#include <QDialog>

class GitService;
class GraphDelegate;
class GraphModel;
class QLabel;
class QPlainTextEdit;
class QTableWidget;
class QTableView;

// Revision graph dialog (the /command:revisiongraph equivalent): the revision
// table with the lane graph painted into the first column (GraphModel +
// GraphDelegate), plus the Log-dialog-style details pane (message body and
// changed files of the clicked revision). startSha (optional) preselects that
// revision. The graph column width follows the lane count; the table scrolls
// horizontally when there are more lanes than fit.
class RevisionGraphDialog : public QDialog
{
    Q_OBJECT

public:
    explicit RevisionGraphDialog(GitService *git, const QString &startSha = QString(),
                                  QWidget *parent = nullptr);

    GraphModel *graphModel() const { return m_model; }

    // Current status line (for tests; the dialog reports load results there).
    QString statusLabelText() const;

private slots:
    void onRevisionSelected();

private:
    GitService *m_git;
    GraphModel *m_model;
    GraphDelegate *m_delegate;
    QTableView *m_graphTable;
    QPlainTextEdit *m_messageView;
    QTableWidget *m_changesTable;
    QLabel *m_statusLabel;
};
