#pragma once

// MainWindow for tortoiseudiff: file list + DiffView + find bar + navigation.
//
// The whole diff is rendered in a single document (upstream TortoiseUDiff
// behavior); the file list jumps to a file, F8/Shift+F8 move between hunks
// (across file boundaries), Ctrl+PgUp/PgDown between files.

#include <QMainWindow>

#include "diffmodel.h"

class DiffView;
class QLabel;
class QListWidget;
class QCheckBox;
class QLineEdit;
class QWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

    /// Loads a .diff/.patch file. Returns false with lastError() set on I/O
    /// failure (parse problems are reported through the model, not here).
    bool loadDiffFile(const QString &path);
    /// Parses and displays already-read diff text.
    bool loadDiffText(const QString &text, const QString &sourceName);
    bool readStdinDiff();

    const udiff::DiffModel &model() const { return m_model; }
    QString lastError() const { return m_lastError; }
    QString sourceName() const { return m_sourceName; }

    /// DiffView accessor (used by the offscreen widget tests).
    DiffView *diffView() const { return m_view; }

    int fileCount() const { return m_model.fileCount(); }
    int currentFileIndex() const;
    bool selectFile(int index);
    int hunkCount() const;
    bool gotoHunk(int index);
    int currentHunkIndex() const;
    void gotoNextHunk();
    void gotoPrevHunk();
    void gotoNextFile();
    void gotoPrevFile();

    void setFindBarVisible(bool visible);
    bool findNext(const QString &needle, bool caseSensitive);
    bool findPrev(const QString &needle, bool caseSensitive);

private:
    void buildUi();
    void rebuildFileList();
    void refreshStatus();
    void showIssues();
    void doFind(bool backward);
    void syncFileListRow();

    udiff::DiffModel m_model;
    QString m_sourceName;
    QString m_lastError;

    DiffView *m_view = nullptr;
    QListWidget *m_fileList = nullptr;
    QWidget *m_findBar = nullptr;
    QLineEdit *m_findInput = nullptr;
    QCheckBox *m_findCase = nullptr;
    QLabel *m_findStatus = nullptr;
    QLabel *m_statusSummary = nullptr;
    QLabel *m_statusIssues = nullptr;
};
