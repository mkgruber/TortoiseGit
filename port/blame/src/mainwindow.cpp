#include "mainwindow.h"

#include <QAction>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QStatusBar>
#include <QTextBrowser>
#include <QVBoxLayout>

#include <utility>

#include "authorcolors.h"
#include "blameview.h"

namespace {

QString htmlEscaped(const QString &text)
{
    return text.toHtmlEscaped();
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    buildUi();
}

void MainWindow::buildUi()
{
    setObjectName(QStringLiteral("tortoiseblame-mainwindow"));

    // --- find bar -----------------------------------------------------------
    QWidget *findBar = new QWidget(this);
    findBar->setObjectName(QStringLiteral("findbar"));
    m_findInput = new QLineEdit(findBar);
    m_findInput->setObjectName(QStringLiteral("findInput"));
    m_findInput->setPlaceholderText(tr("Find in blame (Ctrl+F, F3 next, Shift+F3 previous)"));
    m_findInput->setClearButtonEnabled(true);
    m_findCase = new QCheckBox(tr("Match case"), findBar);
    m_findPrevButton = new QPushButton(tr("Previous"), findBar);
    m_findPrevButton->setObjectName(QStringLiteral("findPrevButton"));
    m_findNextButton = new QPushButton(tr("Next"), findBar);
    m_findNextButton->setObjectName(QStringLiteral("findNextButton"));
    m_findStatus = new QLabel(findBar);
    m_findStatus->setObjectName(QStringLiteral("findStatus"));

    QHBoxLayout *findLayout = new QHBoxLayout(findBar);
    findLayout->setContentsMargins(6, 4, 6, 4);
    findLayout->addWidget(m_findInput, 1);
    findLayout->addWidget(m_findCase);
    findLayout->addWidget(m_findPrevButton);
    findLayout->addWidget(m_findNextButton);
    findLayout->addWidget(m_findStatus);

    // --- central: blame view + info panel ----------------------------------
    QSplitter *splitter = new QSplitter(Qt::Horizontal, this);
    m_view = new BlameView(splitter);
    m_infoPanel = new QTextBrowser(splitter);
    m_infoPanel->setObjectName(QStringLiteral("infoPanel"));
    m_infoPanel->setOpenExternalLinks(false);
    m_infoPanel->setMinimumWidth(220);
    splitter->addWidget(m_view);
    splitter->addWidget(m_infoPanel);
    splitter->setStretchFactor(0, 4);
    splitter->setStretchFactor(1, 1);

    QWidget *central = new QWidget(this);
    QVBoxLayout *centralLayout = new QVBoxLayout(central);
    centralLayout->setContentsMargins(0, 0, 0, 0);
    centralLayout->setSpacing(0);
    centralLayout->addWidget(findBar);
    centralLayout->addWidget(splitter, 1);
    setCentralWidget(central);

    // --- status bar ----------------------------------------------------------
    m_statusSummary = new QLabel(this);
    m_statusSummary->setObjectName(QStringLiteral("statusSummary"));
    m_statusIssues = new QLabel(this);
    m_statusIssues->setObjectName(QStringLiteral("statusIssues"));
    m_statusIssues->setTextFormat(Qt::RichText);
    statusBar()->addWidget(m_statusSummary, 1);
    statusBar()->addPermanentWidget(m_statusIssues);
    connect(m_statusIssues, &QLabel::linkActivated, this, &MainWindow::showIssues);

    // --- wiring --------------------------------------------------------------
    connect(m_view, &BlameView::currentLineChanged, this,
            &MainWindow::rebuildInfoPanel);
    connect(m_findInput, &QLineEdit::returnPressed, this, [this]() { doFind(false); });
    connect(m_findNextButton, &QPushButton::clicked, this, [this]() { doFind(false); });
    connect(m_findPrevButton, &QPushButton::clicked, this, [this]() { doFind(true); });
    connect(m_findCase, &QCheckBox::toggled, this, [this]() { doFind(false); });

    QAction *focusFind = new QAction(this);
    focusFind->setShortcut(QKeySequence::Find);
    connect(focusFind, &QAction::triggered, this, [this]() {
        m_findInput->setFocus();
        m_findInput->selectAll();
    });
    addAction(focusFind);
}

void MainWindow::loadBlameResult(const blame::BlameResult &result)
{
    m_sourceName = result.relativePath.isEmpty()
                        ? QString()
                        : result.relativePath;
    m_rev = result.rev;
    m_revisionCount = result.revisionCount;
    loadBlameModel(result.model, m_sourceName);
}

void MainWindow::loadBlameModel(const blame::BlameModel &model,
                                const QString &sourceName)
{
    m_model = model;
    m_sourceName = sourceName;
    if (m_rev.isEmpty())
        m_rev = QStringLiteral("HEAD");
    m_targetLine = 0;
    m_matches.clear();
    m_currentMatch = -1;

    m_view->setBlameModel(&m_model);
    setWindowTitle(QStringLiteral("tortoiseblame — %1 @ %2")
                       .arg(m_sourceName, m_rev));
    refreshStatus();
    rebuildInfoPanel(m_view->currentLineNumber());
}

void MainWindow::refreshStatus()
{
    m_statusSummary->setText(
        QStringLiteral("%1 @ %2 — %3 lines — %4 distinct commits — %5 revisions")
            .arg(m_sourceName.isEmpty() ? QStringLiteral("(embedded sample)")
                                        : m_sourceName,
                 m_rev)
            .arg(m_model.lineCount())
            .arg(m_model.commitCount())
            .arg(m_revisionCount));
    m_statusIssues->setText(
        m_model.issues.isEmpty()
            ? QString()
            : QStringLiteral("<a href=\"#issues\">%1</a>")
                  .arg(tr("%n parse issue(s)", nullptr, m_model.issues.size())));
    m_statusIssues->setToolTip(m_model.issues.join(QLatin1Char('\n')));
}

void MainWindow::showIssues()
{
    QString text = m_model.issues.join(QLatin1Char('\n'));
    if (m_model.droppedIssues > 0)
        text += QStringLiteral("\n(+ %1 more)")
                    .arg(m_model.droppedIssues);
    QMessageBox::information(this, QStringLiteral("tortoiseblame"),
                              text.isEmpty() ? tr("No parse issues.") : text);
}

int MainWindow::setTargetLine(int lineNumber)
{
    const int last = m_model.isEmpty() ? 0 : m_model.lines.last().lineNumber;
    int target = lineNumber;
    if (target > last)
        target = last;
    if (target < 1)
        target = 1;
    if (m_model.isEmpty())
        target = 0;
    m_targetLine = target;
    if (target > 0) {
        m_view->setTargetLine(target);
        if (target != lineNumber) {
            statusBar()->showMessage(
                tr("Requested line %1 is beyond the last line; highlighting line %2.")
                    .arg(lineNumber).arg(target), 10000);
        }
    }
    return target;
}

int MainWindow::currentLineNumber() const
{
    return m_view->currentLineNumber();
}

QString MainWindow::statusSummary() const
{
    return m_statusSummary->text();
}

QString MainWindow::infoPanelText() const
{
    return m_infoPanel->toPlainText();
}

void MainWindow::rebuildInfoPanel(int lineNumber)
{
    if (lineNumber <= 0) {
        m_infoPanel->clear();
        return;
    }
    const int row = m_view->rowForLineNumber(lineNumber);
    const blame::BlameLine line =
        (row >= 0) ? m_model.lines.at(row) : blame::BlameLine();
    const blame::CommitInfo *commit = m_model.commitForSha(line.sha);

    QString authorColor;
    QString html;

    if (commit && commit->fakeAncestor) {
        html += QStringLiteral("<h4>%1</h4>")
                    .arg(tr("Not in any commit"));
        html += QStringLiteral("<p>%1</p>")
                    .arg(tr("This line is not part of any commit "
                            "(uncommitted local change)."));
    }
    if (commit) {
        const QColor color = blame::AuthorColors::textColor(commit->author);
        authorColor = color.name();
        html += QStringLiteral(
                    "<table width=\"100%\" cellpadding=\"2\">"
                    "<tr><td><b>%1</b></td><td>%2</td></tr>"
                    "<tr><td>Commit</td><td><code>%3</code></td></tr>"
                    "<tr><td>Author</td><td><span style=\"color:%4\"><b>%5</b></span> "
                    "&lt;%6&gt;</td></tr>"
                    "<tr><td>Author date</td><td>%7</td></tr>"
                    "<tr><td>Committer</td><td>%8 &lt;%9&gt;</td></tr>"
                    "<tr><td>Commit date</td><td>%10</td></tr>"
                    "<tr><td>File</td><td><code>%11</code></td></tr>"
                    "<tr><td>Line</td><td>%12 (original: %13)</td></tr>")
                    .arg(htmlEscaped(commit->summary),
                         commit->boundary ? tr("boundary commit") : QString(),
                         htmlEscaped(commit->sha),
                         authorColor,
                         htmlEscaped(commit->author),
                         htmlEscaped(commit->authorMail),
                         htmlEscaped(commit->authorDateFull()),
                         htmlEscaped(commit->committer),
                         htmlEscaped(commit->committerMail),
                         htmlEscaped(commit->committerDateFull()),
                         htmlEscaped(commit->filename),
                         QString::number(line.lineNumber),
                         QString::number(line.origLineNumber));
        if (commit->hasPrevious) {
            html += QStringLiteral(
                        "<tr><td>Previous</td><td><code>%1</code> (%2)</td></tr>")
                        .arg(htmlEscaped(commit->previousSha.left(8)),
                             htmlEscaped(commit->previousFile));
        }
        html += QStringLiteral("</table>");
    }
    m_infoPanel->setHtml(html);
}

void MainWindow::collectMatches(const QString &needle, bool caseSensitive)
{
    m_matches.clear();
    if (needle.isEmpty())
        return;
    const QString fixed = caseSensitive
                              ? needle
                              : needle.toLower();
    for (const blame::BlameLine &line : std::as_const(m_model.lines)) {
        bool hit = false;
        const auto contains = [&fixed, caseSensitive](QString value) {
            if (!caseSensitive)
                value = value.toLower();
            return value.contains(fixed);
        };
        hit = contains(line.text) || contains(line.author) || contains(line.sha)
              || contains(line.summary)
              || contains(blame::BlameModel::formatDate(line.authorTime,
                                                        line.authorTz));
        if (hit)
            m_matches.append(line.lineNumber);
    }
}

void MainWindow::doFind(bool backward)
{
    const QString needle = m_findInput->text();
    m_caseSensitive = m_findCase->isChecked();
    collectMatches(needle, m_caseSensitive);
    m_view->setMatchLines(QSet<int>(m_matches.cbegin(), m_matches.cend()));
    if (m_matches.isEmpty()) {
        m_findStatus->setText(tr("No matches"));
        m_currentMatch = -1;
        return;
    }
    // Start from the current line; wrap around.
    const int current = m_view->currentLineNumber();
    int index;
    if (!backward) {
        index = 0;
        for (int k = 0; k < m_matches.size(); ++k) {
            if (m_matches.at(k) > current) {
                index = k;
                break;
            }
        }
    } else {
        index = m_matches.size() - 1;
        for (int k = m_matches.size() - 1; k >= 0; --k) {
            if (m_matches.at(k) < current) {
                index = k;
                break;
            }
        }
    }
    gotoMatch(index);
}

void MainWindow::gotoMatch(int matchIndex)
{
    if (matchIndex < 0 || matchIndex >= m_matches.size())
        return;
    m_currentMatch = matchIndex;
    const int line = m_matches.at(matchIndex);
    m_view->setCurrentLineNumber(line);
    m_findStatus->setText(tr("%1/%2").arg(matchIndex + 1).arg(m_matches.size()));
}

bool MainWindow::findNext(const QString &needle, bool caseSensitive)
{
    m_findInput->setText(needle);
    {
        const QSignalBlocker blocker(m_findCase);
        m_findCase->setChecked(caseSensitive);
    }
    doFind(false);
    return !m_matches.isEmpty();
}

bool MainWindow::findPrev(const QString &needle, bool caseSensitive)
{
    m_findInput->setText(needle);
    {
        const QSignalBlocker blocker(m_findCase);
        m_findCase->setChecked(caseSensitive);
    }
    doFind(true);
    return !m_matches.isEmpty();
}
