#include "mainwindow.h"

#include <QApplication>
#include <QCheckBox>
#include <QFile>
#include <QFileDevice>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QShortcut>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QToolBar>
#include <QVBoxLayout>

#include "diffview.h"

#ifndef TORTOISEUDIFF_VERSION
#define TORTOISEUDIFF_VERSION "0.1.0"
#endif

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("TortoiseUDiff"));
    resize(1000, 700);
    buildUi();
}

void MainWindow::buildUi()
{
    // --- Actions -----------------------------------------------------------
    QAction *openAct = new QAction(style()->standardIcon(QStyle::SP_DirOpenIcon),
                                   tr("&Open diff..."), this);
    openAct->setShortcut(QKeySequence::Open);
    connect(openAct, &QAction::triggered, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            this, tr("Open diff file"), QString(),
            tr("Diffs (*.diff *.patch);;All files (*)"));
        if (!path.isEmpty())
            loadDiffFile(path);
    });

    QAction *quitAct = new QAction(tr("E&xit"), this);
    quitAct->setShortcut(QKeySequence::Quit);
    connect(quitAct, &QAction::triggered, this, &QWidget::close);

    QAction *prevFileAct = new QAction(style()->standardIcon(QStyle::SP_ArrowBack),
                                       tr("Previous &file"), this);
    prevFileAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+PgUp")));
    connect(prevFileAct, &QAction::triggered, this, &MainWindow::gotoPrevFile);

    QAction *nextFileAct = new QAction(style()->standardIcon(QStyle::SP_ArrowForward),
                                       tr("Next fi&le"), this);
    nextFileAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+PgDown")));
    connect(nextFileAct, &QAction::triggered, this, &MainWindow::gotoNextFile);

    QAction *prevHunkAct = new QAction(tr("Previous hun&k"), this);
    prevHunkAct->setShortcut(QKeySequence(QStringLiteral("Shift+F8")));
    connect(prevHunkAct, &QAction::triggered, this, &MainWindow::gotoPrevHunk);

    QAction *nextHunkAct = new QAction(tr("Next &hunk"), this);
    nextHunkAct->setShortcut(QKeySequence(QStringLiteral("F8")));
    connect(nextHunkAct, &QAction::triggered, this, &MainWindow::gotoNextHunk);

    QAction *findAct = new QAction(style()->standardIcon(QStyle::SP_FileDialogContentsView),
                                   tr("&Find..."), this);
    findAct->setShortcut(QKeySequence::Find);
    connect(findAct, &QAction::triggered, this, [this]() {
        setFindBarVisible(!m_findBar->isVisible());
    });

    QAction *aboutAct = new QAction(tr("&About tortoiseudiff"), this);
    connect(aboutAct, &QAction::triggered, this, [this]() {
        QMessageBox::about(this, tr("About tortoiseudiff"),
                           QStringLiteral("<p><b>tortoiseudiff</b> %1</p>"
                                          "<p>The cross-platform TortoiseUDiff — "
                                          "unified diff viewer of the TortoiseGit "
                                          "port.</p>")
                               .arg(QLatin1String(TORTOISEUDIFF_VERSION)));
    });

    // --- Menus / toolbar ---------------------------------------------------
    QMenu *fileMenu = menuBar()->addMenu(tr("&File"));
    fileMenu->addAction(openAct);
    fileMenu->addSeparator();
    fileMenu->addAction(quitAct);

    QMenu *navMenu = menuBar()->addMenu(tr("&Navigate"));
    navMenu->addAction(prevFileAct);
    navMenu->addAction(nextFileAct);
    navMenu->addSeparator();
    navMenu->addAction(prevHunkAct);
    navMenu->addAction(nextHunkAct);
    navMenu->addSeparator();
    navMenu->addAction(findAct);

    QMenu *helpMenu = menuBar()->addMenu(tr("&Help"));
    helpMenu->addAction(aboutAct);

    QToolBar *toolbar = addToolBar(tr("Main"));
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolbar->addAction(openAct);
    toolbar->addSeparator();
    toolbar->addAction(prevFileAct);
    toolbar->addAction(nextFileAct);
    toolbar->addAction(prevHunkAct);
    toolbar->addAction(nextHunkAct);
    toolbar->addSeparator();
    toolbar->addAction(findAct);

    // --- Find bar ----------------------------------------------------------
    m_findBar = new QWidget(this);
    m_findBar->hide();
    QHBoxLayout *findLayout = new QHBoxLayout(m_findBar);
    findLayout->setContentsMargins(6, 2, 6, 2);
    QLabel *findLabel = new QLabel(tr("Find:"), m_findBar);
    m_findInput = new QLineEdit(m_findBar);
    m_findInput->setClearButtonEnabled(true);
    m_findCase = new QCheckBox(tr("Match &case"), m_findBar);
    QPushButton *prevButton = new QPushButton(tr("Previous"), m_findBar);
    QPushButton *nextButton = new QPushButton(tr("Next"), m_findBar);
    m_findStatus = new QLabel(m_findBar);
    m_findStatus->setStyleSheet(QStringLiteral("color: #b00; padding: 0 4px;"));
    findLayout->addWidget(findLabel);
    findLayout->addWidget(m_findInput, 1);
    findLayout->addWidget(m_findCase);
    findLayout->addWidget(prevButton);
    findLayout->addWidget(nextButton);
    findLayout->addWidget(m_findStatus);

    connect(m_findInput, &QLineEdit::textChanged, this, [this]() { doFind(false); });
    connect(m_findInput, &QLineEdit::returnPressed, this, [this]() { doFind(false); });
    connect(nextButton, &QPushButton::clicked, this, [this]() { doFind(false); });
    connect(prevButton, &QPushButton::clicked, this, [this]() { doFind(true); });
    QShortcut *escShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), m_findBar);
    connect(escShortcut, &QShortcut::activated, this, [this]() {
        setFindBarVisible(false);
        m_view->setFocus();
    });

    // --- Central widget: file list + diff view -----------------------------
    QWidget *central = new QWidget(this);
    QVBoxLayout *centralLayout = new QVBoxLayout(central);
    centralLayout->setContentsMargins(0, 0, 0, 0);
    centralLayout->setSpacing(0);
    centralLayout->addWidget(m_findBar);

    QSplitter *splitter = new QSplitter(Qt::Horizontal, central);
    m_fileList = new QListWidget(splitter);
    m_fileList->setMinimumWidth(160);
    connect(m_fileList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0)
            selectFile(row);
    });
    m_view = new DiffView(splitter);
    splitter->addWidget(m_fileList);
    splitter->addWidget(m_view);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({220, 780});
    centralLayout->addWidget(splitter, 1);
    setCentralWidget(central);

    QAction *selectAllAct = new QAction(tr("Select &all"), this);
    selectAllAct->setShortcut(QKeySequence::SelectAll);
    connect(selectAllAct, &QAction::triggered, m_view, &QPlainTextEdit::selectAll);
    addAction(selectAllAct);

    // --- Status bar ---------------------------------------------------------
    m_statusSummary = new QLabel(this);
    statusBar()->addWidget(m_statusSummary);
    m_statusIssues = new QLabel(this);
    m_statusIssues->hide();
    connect(m_statusIssues, &QLabel::linkActivated, this,
            [this](const QString &) { showIssues(); });
    statusBar()->addPermanentWidget(m_statusIssues);
}

bool MainWindow::loadDiffFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        m_lastError = tr("Cannot open '%1': %2").arg(path, file.errorString());
        return false;
    }
    const QByteArray raw = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        m_lastError = tr("Cannot read '%1': %2").arg(path, file.errorString());
        return false;
    }
    file.close();
    return loadDiffText(QString::fromUtf8(raw), QFileInfo(path).fileName());
}

bool MainWindow::loadDiffText(const QString &text, const QString &sourceName)
{
    m_model = udiff::DiffModel::parse(text);
    m_sourceName = sourceName;
    setWindowTitle(sourceName.isEmpty()
                       ? QStringLiteral("TortoiseUDiff")
                       : tr("%1 — TortoiseUDiff").arg(sourceName));
    rebuildFileList();
    refreshStatus();
    return true;
}

bool MainWindow::readStdinDiff()
{
    QFile in;
    if (!in.open(stdin, QIODevice::ReadOnly)) {
        m_lastError = tr("Cannot read standard input: %1").arg(in.errorString());
        return false;
    }
    const QByteArray raw = in.readAll();
    if (in.error() != QFileDevice::NoError) {
        m_lastError = tr("Cannot read standard input: %1").arg(in.errorString());
        return false;
    }
    in.close();
    return loadDiffText(QString::fromUtf8(raw), QStringLiteral("(standard input)"));
}

void MainWindow::rebuildFileList()
{
    m_fileList->blockSignals(true);
    m_fileList->clear();
    for (const udiff::FileDiff &f : m_model.files) {
        QString label = f.displayPath;
        if (f.isBinary)
            label += tr(" (binary)");
        new QListWidgetItem(label, m_fileList);
    }
    const int count = m_fileList->count();
    m_fileList->setVisible(count > 1);
    if (count > 0)
        m_fileList->setCurrentRow(0);
    else
        m_fileList->setCurrentRow(-1);
    m_fileList->blockSignals(false);

    m_view->setModel(&m_model);
    refreshStatus();
}

void MainWindow::refreshStatus()
{
    m_statusSummary->setText(tr("%1 file(s), %2 hunk(s), %3 line(s)")
                                 .arg(m_model.fileCount())
                                 .arg(m_model.hunkCount())
                                 .arg(m_model.lineCount()));
    if (m_model.issues.isEmpty()) {
        m_statusIssues->hide();
    } else {
        m_statusIssues->setText(
            tr("<a href=\"#issues\">%1 parse issue(s)…</a>").arg(m_model.issues.size()));
        m_statusIssues->show();
    }
}

void MainWindow::showIssues()
{
    QMessageBox::information(this, tr("Parse issues"),
                             m_model.issues.join(QLatin1Char('\n')));
}

int MainWindow::currentFileIndex() const
{
    return m_view->currentFileIndex();
}

bool MainWindow::selectFile(int index)
{
    if (index < 0 || index >= m_model.fileCount())
        return false;
    m_view->gotoFile(index);
    syncFileListRow();
    return true;
}

int MainWindow::hunkCount() const
{
    return m_view->hunkCount();
}

bool MainWindow::gotoHunk(int index)
{
    return m_view->gotoHunk(index);
}

int MainWindow::currentHunkIndex() const
{
    return m_view->currentHunkIndex();
}

void MainWindow::gotoNextHunk()
{
    const int cur = m_view->currentHunkIndex();
    if (cur + 1 < m_view->hunkCount()) {
        m_view->gotoHunk(cur + 1);
        syncFileListRow();
    } else {
        statusBar()->showMessage(tr("No more hunks"), 2000);
    }
}

void MainWindow::gotoPrevHunk()
{
    if (m_view->hunkCount() == 0) {
        statusBar()->showMessage(tr("No hunks"), 2000);
        return;
    }
    const int cur = m_view->currentHunkIndex();
    m_view->gotoHunk(cur > 0 ? cur - 1 : 0);
    syncFileListRow();
}

void MainWindow::gotoNextFile()
{
    const int cur = currentFileIndex();
    if (cur + 1 < fileCount()) {
        selectFile(cur + 1);
    } else {
        statusBar()->showMessage(tr("No more files"), 2000);
    }
}

void MainWindow::gotoPrevFile()
{
    const int cur = currentFileIndex();
    if (cur > 0) {
        selectFile(cur - 1);
    } else {
        statusBar()->showMessage(tr("No previous file"), 2000);
    }
}

void MainWindow::syncFileListRow()
{
    const int row = m_view->currentFileIndex();
    if (row >= 0 && m_fileList->currentRow() != row) {
        m_fileList->blockSignals(true);
        m_fileList->setCurrentRow(row);
        m_fileList->blockSignals(false);
    }
}

void MainWindow::setFindBarVisible(bool visible)
{
    m_findBar->setVisible(visible);
    if (visible) {
        m_findInput->setFocus();
        m_findInput->selectAll();
    }
}

bool MainWindow::findNext(const QString &needle, bool caseSensitive)
{
    const bool found = m_view->findText(needle, false, caseSensitive);
    if (found)
        syncFileListRow();
    return found;
}

bool MainWindow::findPrev(const QString &needle, bool caseSensitive)
{
    const bool found = m_view->findText(needle, true, caseSensitive);
    if (found)
        syncFileListRow();
    return found;
}

void MainWindow::doFind(bool backward)
{
    const QString needle = m_findInput->text();
    if (needle.isEmpty()) {
        m_findStatus->clear();
        return;
    }
    bool wrapped = false;
    const bool found = m_view->findText(needle, backward, m_findCase->isChecked(), &wrapped);
    if (found)
        syncFileListRow();
    m_findStatus->setText(found ? (wrapped ? tr("Wrapped") : QString())
                                : tr("Not found"));
}
