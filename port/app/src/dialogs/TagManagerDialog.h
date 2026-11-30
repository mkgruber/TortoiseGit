#pragma once

#include <QDialog>

class GitService;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

// Tag manager: list of tags (name, target, annotated/lightweight), creating
// lightweight or annotated tags (with message) at a revision, and deleting.
class TagManagerDialog : public QDialog
{
    Q_OBJECT

public:
    explicit TagManagerDialog(GitService *git, QWidget *parent = nullptr);

    void refresh();

private slots:
    void onCreateClicked();
    void onDeleteClicked();

private:
    GitService *m_git;
    QTableWidget *m_tagTable;
    QLineEdit *m_nameEdit;
    QLineEdit *m_revEdit;
    QCheckBox *m_annotatedCheck;
    QPlainTextEdit *m_messageEdit;
    QPushButton *m_createButton;
    QPushButton *m_deleteButton;
    QLabel *m_statusLabel;
};
