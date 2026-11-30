#pragma once

// MainWindow — the tortoisemerge 4-pane conflict viewer/editor.
//
// Layout (TortoiseMerge-style): Base | Mine | Theirs read-only panes in a
// row on top (no Base pane in 2-way mode), the editable Merged pane below.
// A toolbar carries the conflict list (combo), prev/next navigation and the
// per-conflict actions (Use mine / Use theirs / Use base / Manual edit),
// plus Save and Close. The panes scroll synchronously and the current
// conflict is highlighted in every pane.
//
// Authoritative merge state: the Merged pane text. Unresolved conflicts are
// the conflict marker blocks currently present in that text (scanned with
// the same strict marker test the model uses), so manual edits anywhere in
// the text can never desynchronize the navigation. The per-conflict buttons
// splice the chosen side into the text and are fully undoable (Ctrl+Z).
//
// Exit semantics (§C1): a successful Save followed by closing exits with 0
// (Outcome::Saved); closing without saving — with or without a prompt —
// exits with 1 (Outcome::Aborted, "aborted, resolution not saved"). The
// unsaved-changes guard offers Save / Discard / Cancel on interactive close.
// These paths are public so the --selftest hook and the offscreen widget
// tests drive exactly the production code.

#include <QMainWindow>
#include <QVector>

#include "mergemodel.h"

class QComboBox;
class QLabel;

namespace merge {

class MergePane;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    enum class Outcome
    {
        Running,
        Saved,
        Aborted
    };

    explicit MainWindow(const MergeSession &session, QWidget *parent = nullptr);

    // -- state / exit-path API (used by main(), --selftest and tests) --
    bool save();                       ///< writes <merged>; updates state; false on failure
    bool isDirty() const { return m_dirty; }
    Outcome outcome() const { return m_outcome; }

    void saveAndClose();               ///< Save button path: save + close (exit 0 on success)
    void discardAndClose();            ///< close without saving (exit 1)

    // -- conflict state --
    int remainingConflicts() const;    ///< unresolved marker blocks in the Merged text
    int resolvedCount() const { return m_resolvedCount; }
    int currentConflictNumber() const; ///< 1-based among remaining; 0 if none
    int currentConflictLine() const;    ///< 1-based Merged line of the current block start

    // -- conflict actions (the toolbar buttons) --
    void resolveCurrent(Resolution resolution); ///< Use mine/theirs/base on the current block
    void manualEditCurrent();                    ///< Manual edit: focus the block in the Merged pane
    bool nextConflict();
    bool prevConflict();

    // -- test accessors --
    const MergeSession &session() const { return m_session; }
    MergePane *basePane() const { return m_basePane; }
    MergePane *minePane() const { return m_minePane; }
    MergePane *theirsPane() const { return m_theirsPane; }
    MergePane *mergedPane() const { return m_mergedPane; }
    int conflictComboCount() const;

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    struct PaneBlock
    {
        int startLine = 0; ///< 0-based line of the '<<<<<<<' marker
        int lineCount = 0; ///< lines including both marker lines
    };
    enum class CloseIntent
    {
        Interactive,
        Save,
        Discard
    };

    void setupUi();
    QVector<PaneBlock> scanBlocks() const;
    int currentBlockIndex(const QVector<PaneBlock> &blocks) const;
    void resolveBlock(int indexInList, const QVector<PaneBlock> &blocks,
                      Resolution resolution);
    void gotoBlock(const PaneBlock &block);
    void selectCurrentConflict();
    void refreshConflictUi();
    void updatePaneHighlights();
    void syncScrollFrom(MergePane *source, int value);
    void updateStateLabel();
    void onMergedEdited();

    MergeSession m_session;
    MergePane *m_basePane = nullptr;
    MergePane *m_minePane = nullptr;
    MergePane *m_theirsPane = nullptr;
    MergePane *m_mergedPane = nullptr;
    QComboBox *m_conflictCombo = nullptr;
    QLabel *m_stateLabel = nullptr;
    class QAction *m_useMineAction = nullptr;
    class QAction *m_useTheirsAction = nullptr;
    class QAction *m_useBaseAction = nullptr;
    class QAction *m_manualAction = nullptr;
    class QAction *m_prevAction = nullptr;
    class QAction *m_nextAction = nullptr;
    class QAction *m_saveAction = nullptr;

    bool m_loading = true;
    bool m_dirty = false;        ///< unsaved edits since the last save
    bool m_savedCurrent = false; ///< the current text was saved
    bool m_inScrollSync = false;
    int m_resolvedCount = 0;     ///< blocks resolved via buttons this session
    int m_currentBlockStart = 0;///< 0-based Merged line of the current block (0 = none)
    int m_mineSpanCursor = 0;    ///< monotonic findSpanStart cursors (highlight)
    int m_baseSpanCursor = 0;
    int m_theirsSpanCursor = 0;
    Outcome m_outcome = Outcome::Running;
    CloseIntent m_closeIntent = CloseIntent::Interactive;
};

} // namespace merge
