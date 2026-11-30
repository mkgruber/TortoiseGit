// MainWindow implementation — see mainwindow.h.

#include "mainwindow.h"

#include <QAction>
#include <QCloseEvent>
#include <QComboBox>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QToolBar>
#include <QVBoxLayout>

#include "mergeio.h"
#include "mergepane.h"

namespace merge {

MainWindow::MainWindow(const MergeSession &session, QWidget *parent)
    : QMainWindow(parent)
    , m_session(session)
{
    setupUi();

    m_basePane->setContent(m_session.baseText);
    m_minePane->setContent(m_session.mineText);
    m_theirsPane->setContent(m_session.theirsText);
    m_mergedPane->setContent(m_session.model.normalizedMergedText());

    if (m_session.twoWay) {
        m_basePane->hide();
        m_useBaseAction->setEnabled(false);
    }

    m_loading = false;
    refreshConflictUi();
}

void MainWindow::setupUi()
{
    const QString mergedName = QFileInfo(m_session.mergedPath).fileName();
    setWindowTitle(QStringLiteral("tortoisemerge - %1").arg(mergedName));

    QToolBar *toolbar = addToolBar(QStringLiteral("Merge"));
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);

    m_prevAction =
        toolbar->addAction(QStringLiteral("Previous conflict"), this, &MainWindow::prevConflict);
    m_prevAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+PgUp")));
    m_nextAction =
        toolbar->addAction(QStringLiteral("Next conflict"), this, &MainWindow::nextConflict);
    m_nextAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+PgDown")));

    m_conflictCombo = new QComboBox(this);
    m_conflictCombo->setMinimumWidth(230);
    toolbar->addWidget(m_conflictCombo);
    connect(m_conflictCombo, &QComboBox::activated, this, [this](int index) {
        const QVector<PaneBlock> blocks = scanBlocks();
        if (index >= 0 && index < blocks.size())
            gotoBlock(blocks.at(index));
    });

    toolbar->addSeparator();
    m_useMineAction = toolbar->addAction(QStringLiteral("Use mine"), this, [this]() {
        resolveCurrent(Resolution::Mine);
    });
    m_useTheirsAction = toolbar->addAction(QStringLiteral("Use theirs"), this, [this]() {
        resolveCurrent(Resolution::Theirs);
    });
    m_useBaseAction = toolbar->addAction(QStringLiteral("Use base"), this, [this]() {
        resolveCurrent(Resolution::Base);
    });
    m_manualAction =
        toolbar->addAction(QStringLiteral("Manual edit"), this, &MainWindow::manualEditCurrent);

    toolbar->addSeparator();
    QAction *saveAction = toolbar->addAction(QStringLiteral("Save"), this, [this]() { save(); });
    saveAction->setShortcut(QKeySequence::Save);
    QAction *closeAction = toolbar->addAction(QStringLiteral("Close"), this, [this]() { close(); });
    closeAction->setShortcut(QKeySequence::Close);

    QWidget *central = new QWidget(this);
    QVBoxLayout *rootLayout = new QVBoxLayout(central);
    QSplitter *splitter = new QSplitter(Qt::Vertical, central);
    QSplitter *topSplitter = new QSplitter(Qt::Horizontal, splitter);

    m_basePane = new MergePane(
        QStringLiteral("Base - %1").arg(m_session.baseLabel), true, topSplitter);
    m_basePane->setPathTooltip(m_session.basePath);
    m_minePane = new MergePane(
        QStringLiteral("Mine - %1").arg(m_session.mineLabel), true, topSplitter);
    m_minePane->setPathTooltip(m_session.minePath);
    m_theirsPane = new MergePane(
        QStringLiteral("Theirs - %1").arg(m_session.theirsLabel), true, topSplitter);
    m_theirsPane->setPathTooltip(m_session.theirsPath);

    topSplitter->addWidget(m_basePane);
    topSplitter->addWidget(m_minePane);
    topSplitter->addWidget(m_theirsPane);

    m_mergedPane = new MergePane(QStringLiteral("Merged (editable)"), false, splitter);
    m_mergedPane->setPathTooltip(m_session.mergedPath);

    splitter->addWidget(topSplitter);
    splitter->addWidget(m_mergedPane);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 3);
    rootLayout->addWidget(splitter);
    setCentralWidget(central);

    m_stateLabel = new QLabel(this);
    statusBar()->addWidget(m_stateLabel, 1);

    const QList<MergePane *> panes = {m_basePane, m_minePane, m_theirsPane, m_mergedPane};
    for (MergePane *pane : panes) {
        connect(pane->editor()->verticalScrollBar(), &QScrollBar::valueChanged, this,
                [this, pane](int value) { syncScrollFrom(pane, value); });
    }
    connect(m_mergedPane->editor(), &QPlainTextEdit::textChanged, this,
            &MainWindow::onMergedEdited);

    resize(1150, 760);
}

QVector<MainWindow::PaneBlock> MainWindow::scanBlocks() const
{
    QVector<PaneBlock> blocks;
    const QTextDocument *document = m_mergedPane->editor()->document();
    const int blockCount = document->blockCount();
    const int markerSize = m_session.markerSize;
    int k = 0;
    while (k < blockCount) {
        const QString line = document->findBlockByNumber(k).text();
        if (MergeModel::isMarkerLine(line, QLatin1Char('<'), markerSize)) {
            int end = k;
            bool closed = false;
            for (int j = k + 1; j < blockCount; ++j) {
                if (MergeModel::isMarkerLine(document->findBlockByNumber(j).text(),
                                             QLatin1Char('>'), markerSize)) {
                    end = j;
                    closed = true;
                    break;
                }
            }
            if (!closed)
                end = blockCount - 1; // unterminated block: runs to the text end
            blocks.append({k, end - k + 1});
            k = end + 1;
        } else {
            ++k;
        }
    }
    return blocks;
}

int MainWindow::currentBlockIndex(const QVector<PaneBlock> &blocks) const
{
    const int cursorLine = m_mergedPane->editor()->textCursor().blockNumber();
    for (int k = 0; k < blocks.size(); ++k) {
        const PaneBlock &block = blocks.at(k);
        if (cursorLine >= block.startLine && cursorLine < block.startLine + block.lineCount)
            return k;
        if (block.startLine > cursorLine)
            return k;
    }
    return -1;
}

void MainWindow::refreshConflictUi()
{
    const QVector<PaneBlock> blocks = scanBlocks();
    const int current = currentBlockIndex(blocks);

    {
        const QSignalBlocker blocker(m_conflictCombo);
        m_conflictCombo->clear();
        for (int k = 0; k < blocks.size(); ++k) {
            m_conflictCombo->addItem(
                QStringLiteral("Conflict %1 - line %2")
                    .arg(k + 1)
                    .arg(blocks.at(k).startLine + 1));
        }
        if (current >= 0)
            m_conflictCombo->setCurrentIndex(current);
    }

    const bool hasConflicts = !blocks.isEmpty();
    m_useMineAction->setEnabled(hasConflicts);
    m_useTheirsAction->setEnabled(hasConflicts);
    m_manualAction->setEnabled(hasConflicts);
    m_useBaseAction->setEnabled(hasConflicts && !m_session.twoWay);
    m_prevAction->setEnabled(hasConflicts);
    m_nextAction->setEnabled(hasConflicts);

    m_currentBlockStart = current >= 0 ? blocks.at(current).startLine : 0;
    updatePaneHighlights();
    updateStateLabel();
}

void MainWindow::updateStateLabel()
{
    const int remaining = remainingConflicts();
    QString state;
    if (remaining > 0)
        state = QStringLiteral("Conflict %1 of %2").arg(currentConflictNumber()).arg(remaining);
    else
        state = QStringLiteral("No unresolved conflicts");
    state += QStringLiteral(" | %1 resolved via buttons").arg(m_resolvedCount);
    if (m_dirty)
        state += QStringLiteral(" | unsaved changes");
    else if (m_savedCurrent)
        state += QStringLiteral(" | saved");
    m_stateLabel->setText(state);
}

void MainWindow::onMergedEdited()
{
    if (m_loading)
        return;
    m_dirty = true;
    m_savedCurrent = false;
    refreshConflictUi();
}

void MainWindow::gotoBlock(const PaneBlock &block)
{
    QPlainTextEdit *editor = m_mergedPane->editor();
    const QTextBlock target = editor->document()->findBlockByNumber(block.startLine);
    if (!target.isValid())
        return;
    QTextCursor cursor = editor->textCursor();
    cursor.setPosition(target.position());
    editor->setTextCursor(cursor);
    editor->centerCursor();
    editor->setFocus();

    m_currentBlockStart = block.startLine;
    const QVector<PaneBlock> blocks = scanBlocks();
    for (int k = 0; k < blocks.size(); ++k) {
        if (blocks.at(k).startLine == block.startLine) {
            const QSignalBlocker blocker(m_conflictCombo);
            m_conflictCombo->setCurrentIndex(k);
            break;
        }
    }
    updatePaneHighlights();
    updateStateLabel();
}

void MainWindow::selectCurrentConflict()
{
    const QVector<PaneBlock> blocks = scanBlocks();
    if (blocks.isEmpty()) {
        m_currentBlockStart = 0;
        updatePaneHighlights();
        updateStateLabel();
        return;
    }
    int index = currentBlockIndex(blocks);
    if (index < 0)
        index = 0;
    gotoBlock(blocks.at(index));
}

bool MainWindow::nextConflict()
{
    const QVector<PaneBlock> blocks = scanBlocks();
    if (blocks.isEmpty()) {
        updateStateLabel();
        return false;
    }
    const int cursorLine = m_mergedPane->editor()->textCursor().blockNumber();
    for (const PaneBlock &block : blocks) {
        if (block.startLine > cursorLine) {
            gotoBlock(block);
            return true;
        }
    }
    gotoBlock(blocks.first());
    return true;
}

bool MainWindow::prevConflict()
{
    const QVector<PaneBlock> blocks = scanBlocks();
    if (blocks.isEmpty()) {
        updateStateLabel();
        return false;
    }
    const int cursorLine = m_mergedPane->editor()->textCursor().blockNumber();
    for (int k = blocks.size() - 1; k >= 0; --k) {
        if (blocks.at(k).startLine < cursorLine) {
            gotoBlock(blocks.at(k));
            return true;
        }
    }
    gotoBlock(blocks.last());
    return true;
}

void MainWindow::resolveCurrent(Resolution resolution)
{
    if (resolution == Resolution::Manual) {
        manualEditCurrent();
        return;
    }
    const QVector<PaneBlock> blocks = scanBlocks();
    if (blocks.isEmpty()) {
        updateStateLabel();
        return;
    }
    int index = currentBlockIndex(blocks);
    if (index < 0)
        index = 0;
    resolveBlock(index, blocks, resolution);
}

void MainWindow::resolveBlock(int indexInList, const QVector<PaneBlock> &blocks,
                              Resolution resolution)
{
    const PaneBlock &block = blocks.at(indexInList);
    QPlainTextEdit *editor = m_mergedPane->editor();
    QTextDocument *document = editor->document();

    QStringList blockLines;
    for (int k = block.startLine; k < block.startLine + block.lineCount; ++k)
        blockLines.append(document->findBlockByNumber(k).text());

    QStringList mineLines;
    QStringList baseLines;
    QStringList theirsLines;
    QString parseError;
    if (!MergeModel::parseBlock(blockLines, m_session.markerSize, &mineLines, &baseLines,
                                &theirsLines, &parseError)) {
        statusBar()->showMessage(
            QStringLiteral("This conflict block is malformed (%1) - resolve it by "
                            "editing the merged text manually.")
                .arg(parseError),
            8000);
        manualEditCurrent();
        return;
    }

    QStringList replacement;
    switch (resolution) {
    case Resolution::Mine:
        replacement = mineLines;
        break;
    case Resolution::Theirs:
        replacement = theirsLines;
        break;
    case Resolution::Base:
        replacement = baseLines;
        break;
    case Resolution::Unresolved:
    case Resolution::Manual:
        return;
    }

    const QTextBlock first = document->findBlockByNumber(block.startLine);
    const QTextBlock last =
        document->findBlockByNumber(block.startLine + block.lineCount - 1);
    if (!first.isValid() || !last.isValid())
        return;

    QTextCursor cursor(document);
    cursor.setPosition(first.position());
    cursor.setPosition(last.position() + last.text().length(), QTextCursor::KeepAnchor);
    cursor.insertText(replacement.join(QLatin1Char('\n')));
    editor->setTextCursor(cursor);

    ++m_resolvedCount;
    statusBar()->showMessage(
        QStringLiteral("Conflict %1 resolved (used %2). %3 remaining.")
            .arg(indexInList + 1)
            .arg(resolutionName(resolution))
            .arg(scanBlocks().size()),
        8000);
    selectCurrentConflict();
    updateStateLabel();
}

void MainWindow::manualEditCurrent()
{
    const QVector<PaneBlock> blocks = scanBlocks();
    if (blocks.isEmpty()) {
        updateStateLabel();
        return;
    }
    int index = currentBlockIndex(blocks);
    if (index < 0)
        index = 0;
    const PaneBlock &block = blocks.at(index);

    QPlainTextEdit *editor = m_mergedPane->editor();
    const int contentLine = block.startLine + 1 < block.startLine + block.lineCount
                                ? block.startLine + 1
                                : block.startLine;
    const QTextBlock target = editor->document()->findBlockByNumber(contentLine);
    if (target.isValid()) {
        QTextCursor cursor = editor->textCursor();
        cursor.setPosition(target.position());
        editor->setTextCursor(cursor);
        editor->centerCursor();
    }
    editor->setFocus();

    statusBar()->showMessage(
        QStringLiteral("Conflict %1: edit the merged text manually (delete the "
                        "markers or pick a side).")
            .arg(index + 1),
        8000);
    m_currentBlockStart = block.startLine;
    updatePaneHighlights();
    updateStateLabel();
}

void MainWindow::updatePaneHighlights()
{
    const QVector<PaneBlock> blocks = scanBlocks();
    int index = -1;
    for (int k = 0; k < blocks.size(); ++k) {
        if (blocks.at(k).startLine == m_currentBlockStart) {
            index = k;
            break;
        }
    }
    if (index < 0) {
        index = currentBlockIndex(blocks);
        if (index >= 0)
            m_currentBlockStart = blocks.at(index).startLine;
    }
    const QList<MergePane *> readOnlyPanes = {m_basePane, m_minePane, m_theirsPane};
    if (index < 0) {
        for (MergePane *pane : readOnlyPanes)
            pane->clearHighlight();
        m_mergedPane->clearHighlight();
        return;
    }

    const PaneBlock &block = blocks.at(index);
    m_mergedPane->highlightLines(block.startLine, block.lineCount);

    QStringList blockLines;
    const QTextDocument *document = m_mergedPane->editor()->document();
    for (int k = block.startLine; k < block.startLine + block.lineCount; ++k)
        blockLines.append(document->findBlockByNumber(k).text());

    QStringList mineLines;
    QStringList baseLines;
    QStringList theirsLines;
    QString parseError;
    if (!MergeModel::parseBlock(blockLines, m_session.markerSize, &mineLines, &baseLines,
                                &theirsLines, &parseError)) {
        for (MergePane *pane : readOnlyPanes)
            pane->clearHighlight();
        return;
    }

    auto highlightSpan = [this](MergePane *pane, const QStringList &sectionLines,
                                const QStringList &originalLines, int *spanCursor) {
        if (sectionLines.isEmpty()) {
            pane->clearHighlight();
            return;
        }
        int span = MergeModel::findSpanStart(originalLines, sectionLines, *spanCursor);
        if (span < 0)
            span = MergeModel::findSpanStart(originalLines, sectionLines, 0);
        if (span >= 0) {
            pane->highlightLines(span, sectionLines.size());
            *spanCursor = span + sectionLines.size();
        } else {
            pane->clearHighlight();
        }
    };
    highlightSpan(m_minePane, mineLines, m_session.mineLines, &m_mineSpanCursor);
    highlightSpan(m_basePane, baseLines, m_session.baseLines, &m_baseSpanCursor);
    highlightSpan(m_theirsPane, theirsLines, m_session.theirsLines, &m_theirsSpanCursor);
}

void MainWindow::syncScrollFrom(MergePane *source, int value)
{
    if (m_inScrollSync)
        return;
    m_inScrollSync = true;
    const int sourceMax = source->editor()->verticalScrollBar()->maximum();
    const QList<MergePane *> panes = {m_basePane, m_minePane, m_theirsPane, m_mergedPane};
    for (MergePane *pane : panes) {
        if (pane == source)
            continue;
        QScrollBar *bar = pane->editor()->verticalScrollBar();
        const int target =
            sourceMax > 0 ? int(qint64(value) * bar->maximum() / sourceMax) : 0;
        bar->setValue(target);
    }
    m_inScrollSync = false;
}

bool MainWindow::save()
{
    const QString content = m_mergedPane->editor()->toPlainText();
    QString error;
    if (!writeFile(m_session.mergedPath, content, m_session.eolStyle, m_session.utf8,
                   &error)) {
        statusBar()->showMessage(QStringLiteral("Save failed: %1").arg(error), 12000);
        return false;
    }
    m_savedCurrent = true;
    m_dirty = false;
    m_mergedPane->editor()->document()->setModified(false);
    const int remaining = scanBlocks().size();
    if (remaining > 0)
        statusBar()->showMessage(
            QStringLiteral("Saved to %1 (%2 unresolved conflict blocks remain in the "
                           "text).")
                .arg(m_session.mergedPath)
                .arg(remaining),
            10000);
    else
        statusBar()->showMessage(QStringLiteral("Saved to %1").arg(m_session.mergedPath),
                                 10000);
    updateStateLabel();
    return true;
}

void MainWindow::saveAndClose()
{
    if (!save())
        return;
    m_closeIntent = CloseIntent::Save;
    close();
}

void MainWindow::discardAndClose()
{
    m_closeIntent = CloseIntent::Discard;
    close();
}

int MainWindow::remainingConflicts() const
{
    return scanBlocks().size();
}

int MainWindow::currentConflictNumber() const
{
    const QVector<PaneBlock> blocks = scanBlocks();
    const int index = currentBlockIndex(blocks);
    return index >= 0 ? index + 1 : 0;
}

int MainWindow::currentConflictLine() const
{
    const QVector<PaneBlock> blocks = scanBlocks();
    const int index = currentBlockIndex(blocks);
    return index >= 0 ? blocks.at(index).startLine + 1 : 0;
}

int MainWindow::conflictComboCount() const
{
    return m_conflictCombo->count();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    switch (m_closeIntent) {
    case CloseIntent::Save:
        m_outcome = Outcome::Saved;
        event->accept();
        break;
    case CloseIntent::Discard:
        m_outcome = Outcome::Aborted;
        event->accept();
        break;
    case CloseIntent::Interactive:
        if (!m_dirty) {
            m_outcome = m_savedCurrent ? Outcome::Saved : Outcome::Aborted;
            event->accept();
        } else {
            QMessageBox box(this);
            box.setIcon(QMessageBox::Warning);
            box.setWindowTitle(QStringLiteral("Unsaved changes"));
            box.setText(QStringLiteral("The merged result has unsaved changes."));
            box.setInformativeText(
                QStringLiteral("Save them to '%1' and exit (exit code 0), or discard "
                               "them and exit (exit code 1)?")
                    .arg(m_session.mergedPath));
            QPushButton *saveButton =
                box.addButton(QStringLiteral("Save and exit"), QMessageBox::AcceptRole);
            QPushButton *discardButton =
                box.addButton(QStringLiteral("Discard and exit"), QMessageBox::DestructiveRole);
            box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
            box.exec();
            if (box.clickedButton() == saveButton) {
                if (save()) {
                    m_outcome = Outcome::Saved;
                    event->accept();
                } else {
                    event->ignore();
                }
            } else if (box.clickedButton() == discardButton) {
                m_outcome = Outcome::Aborted;
                event->accept();
            } else {
                event->ignore();
            }
        }
        break;
    }
    m_closeIntent = CloseIntent::Interactive;
}

} // namespace merge
