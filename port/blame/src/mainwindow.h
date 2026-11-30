#pragma once

// MainWindow for tortoiseblame: blame view + find bar + commit info panel
// + status bar. Mirrors the upstream TortoiseGitBlame layout in spirit:
// the monospace blame table in the middle, full commit details for the
// current line on the right, search across text/author/sha/summary.

#include <QMainWindow>

#include "gitblamerunner.h"

class BlameView;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTextBrowser;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

    /// Displays the result of BlameRunner::blameFile (info bar, title, ...).
    void loadBlameResult(const blame::BlameResult &result);
    /// Displays a pre-parsed model (embedded --selftest sample / tests).
    void loadBlameModel(const blame::BlameModel &model, const QString &sourceName);

    const blame::BlameModel &model() const { return m_model; }
    BlameView *blameView() const { return m_view; }

    /// --line support: scroll to + highlight; clamps to the last line and
    /// notes the clamping in the status bar. Returns the effective target.
    int setTargetLine(int lineNumber);
    int targetLine() const { return m_targetLine; }

    /// Search (line text, author, sha, summary, date). Wraps around.
    bool findNext(const QString &needle, bool caseSensitive);
    bool findPrev(const QString &needle, bool caseSensitive);
    int matchCount() const { return m_matches.size(); }
    int currentLineNumber() const;

    QString statusSummary() const;   ///< info-bar text (tests)
    QString infoPanelText() const;   ///< commit panel as plain text (tests)

private:
    void buildUi();
    void rebuildInfoPanel(int lineNumber);
    void refreshStatus();
    void showIssues();
    void collectMatches(const QString &needle, bool caseSensitive);
    void doFind(bool backward);
    void gotoMatch(int matchIndex);

    blame::BlameModel m_model;      // parsed copy owned by the window
    QString m_sourceName;
    QString m_rev;
    int m_revisionCount = 0;
    int m_targetLine = 0;
    QVector<int> m_matches;        // line numbers
    int m_currentMatch = -1;
    bool m_caseSensitive = false;

    BlameView *m_view = nullptr;
    QTextBrowser *m_infoPanel = nullptr;
    QLineEdit *m_findInput = nullptr;
    QCheckBox *m_findCase = nullptr;
    QLabel *m_findStatus = nullptr;
    QLabel *m_statusSummary = nullptr;
    QLabel *m_statusIssues = nullptr;
    QPushButton *m_findNextButton = nullptr;
    QPushButton *m_findPrevButton = nullptr;
};
