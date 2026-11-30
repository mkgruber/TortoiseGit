#include "mainwindow.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QDir>
#include <QDockWidget>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSlider>
#include <QStatusBar>
#include <QStyle>
#include <QToolBar>
#include <QVBoxLayout>

#include "compareview.h"

#ifndef TORTOISEIDIFF_VERSION
#define TORTOISEIDIFF_VERSION "0.1.0"
#endif

namespace {

QString humanSize(qint64 bytes)
{
    if (bytes >= 1024 * 1024)
        return QObject::tr("%1 MB").arg(qreal(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
    if (bytes >= 1024)
        return QObject::tr("%1 KB").arg(qreal(bytes) / 1024.0, 0, 'f', 1);
    return QObject::tr("%1 bytes").arg(bytes);
}

QString describeSide(const QString &label, const idiff::ImagePair::ImageInfo &inf)
{
    if (!inf.loaded)
        return QObject::tr("<b>%1:</b> not loaded — %2").arg(label, inf.error);
    return QObject::tr("<b>%1:</b> %2<br>%3 x %4 px, %5, %6%7")
        .arg(label,
             QDir::toNativeSeparators(inf.path),
             QString::number(inf.size.width()),
             QString::number(inf.size.height()),
             QString::fromLatin1(inf.format.toUpper()),
             humanSize(inf.fileSizeBytes),
             inf.hasAlpha ? QObject::tr(", alpha channel") : QString());
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("TortoiseIDiff"));
    resize(1100, 700);
    buildUi();
}

void MainWindow::buildUi()
{
    // --- Actions -----------------------------------------------------------
    QAction *sideBySideAct = new QAction(tr("&Side-by-side"), this);
    sideBySideAct->setCheckable(true);
    sideBySideAct->setChecked(true);
    QAction *overlayAct = new QAction(tr("&Overlay"), this);
    overlayAct->setCheckable(true);
    m_overlayAct = overlayAct;
    QActionGroup *modeGroup = new QActionGroup(this);
    modeGroup->addAction(sideBySideAct);
    modeGroup->addAction(overlayAct);

    m_blinkAct = new QAction(tr("&Blink"), this);
    m_blinkAct->setShortcut(QKeySequence(QStringLiteral("B")));
    connect(m_blinkAct, &QAction::triggered, this, [this]() {
        m_view->setBlinkEnabled(!m_view->blinkEnabled());
        updateModeControls();
    });

    QAction *zoomInAct = new QAction(style()->standardIcon(QStyle::SP_ArrowUp),
                                     tr("Zoom &in"), this);
    zoomInAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Plus")));
    connect(zoomInAct, &QAction::triggered, this, [this]() { m_view->zoomIn(); });

    QAction *zoomOutAct = new QAction(style()->standardIcon(QStyle::SP_ArrowDown),
                                      tr("Zoom &out"), this);
    zoomOutAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Minus")));
    connect(zoomOutAct, &QAction::triggered, this, [this]() { m_view->zoomOut(); });

    QAction *fitAct = new QAction(tr("&Fit to window"), this);
    fitAct->setShortcut(QKeySequence(QStringLiteral("F")));
    connect(fitAct, &QAction::triggered, this, [this]() { m_view->zoomFit(); });

    QAction *aboutAct = new QAction(tr("&About tortoiseidiff"), this);
    connect(aboutAct, &QAction::triggered, this, [this]() {
        QMessageBox::about(this, tr("About tortoiseidiff"),
                           QStringLiteral("<p><b>tortoiseidiff</b> %1</p>"
                                          "<p>The cross-platform TortoiseIDiff — image "
                                          "comparison of the TortoiseGit port.</p>")
                               .arg(QLatin1String(TORTOISEIDIFF_VERSION)));
    });

    connect(sideBySideAct, &QAction::triggered, this, [this]() {
        m_view->setMode(CompareView::Mode::SideBySide);
        updateModeControls();
    });
    connect(overlayAct, &QAction::triggered, this, [this]() {
        m_view->setMode(CompareView::Mode::Overlay);
        updateModeControls();
    });

    // --- Menus / toolbar ----------------------------------------------------
    QMenu *viewMenu = menuBar()->addMenu(tr("&View"));
    viewMenu->addAction(sideBySideAct);
    viewMenu->addAction(overlayAct);
    viewMenu->addSeparator();
    viewMenu->addAction(m_blinkAct);
    viewMenu->addSeparator();
    viewMenu->addAction(zoomInAct);
    viewMenu->addAction(zoomOutAct);
    viewMenu->addAction(fitAct);

    QMenu *helpMenu = menuBar()->addMenu(tr("&Help"));
    helpMenu->addAction(aboutAct);

    QToolBar *toolbar = addToolBar(tr("Main"));
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolbar->addAction(sideBySideAct);
    toolbar->addAction(overlayAct);
    toolbar->addSeparator();
    toolbar->addAction(m_blinkAct);
    toolbar->addSeparator();
    toolbar->addAction(zoomInAct);
    toolbar->addAction(zoomOutAct);
    toolbar->addAction(fitAct);
    toolbar->addSeparator();

    // --- Alpha blend slider (overlay mode only) -----------------------------
    m_alphaBar = new QWidget(toolbar);
    QHBoxLayout *alphaLayout = new QHBoxLayout(m_alphaBar);
    alphaLayout->setContentsMargins(0, 0, 0, 0);
    QLabel *alphaLabel = new QLabel(tr("Alpha:"), m_alphaBar);
    m_alphaSlider = new QSlider(Qt::Horizontal, m_alphaBar);
    m_alphaSlider->setRange(0, 100);
    m_alphaSlider->setValue(100);
    m_alphaSlider->setFixedWidth(160);
    m_alphaValue = new QLabel(QStringLiteral("100%"), m_alphaBar);
    alphaLayout->addWidget(alphaLabel);
    alphaLayout->addWidget(m_alphaSlider);
    alphaLayout->addWidget(m_alphaValue);
    m_alphaBar->setEnabled(false);
    connect(m_alphaSlider, &QSlider::valueChanged, this, [this](int value) {
        m_view->setAlpha(value);
        m_alphaValue->setText(QStringLiteral("%1%").arg(value));
    });
    toolbar->addWidget(m_alphaBar);

    // --- Central view -------------------------------------------------------
    m_view = new CompareView(this);
    setCentralWidget(m_view);

    // --- Info dock ----------------------------------------------------------
    m_infoDock = new QDockWidget(tr("Image information"), this);
    m_infoDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetClosable);
    QWidget *infoPanel = new QWidget(m_infoDock);
    QVBoxLayout *infoLayout = new QVBoxLayout(infoPanel);
    m_infoLeft = new QLabel(infoPanel);
    m_infoLeft->setTextFormat(Qt::RichText);
    m_infoLeft->setWordWrap(true);
    m_infoRight = new QLabel(infoPanel);
    m_infoRight->setTextFormat(Qt::RichText);
    m_infoRight->setWordWrap(true);
    m_infoSummary = new QLabel(infoPanel);
    infoLayout->addWidget(m_infoLeft);
    infoLayout->addWidget(m_infoRight);
    infoLayout->addWidget(m_infoSummary);
    infoLayout->addStretch(1);
    m_infoDock->setWidget(infoPanel);
    addDockWidget(Qt::BottomDockWidgetArea, m_infoDock);

    QAction *infoAct = m_infoDock->toggleViewAction();
    infoAct->setText(tr("Image &information"));
    viewMenu->addSeparator();
    viewMenu->addAction(infoAct);

    statusBar()->showMessage(tr("Drag to pan, wheel to zoom, F to fit, B to blink"));
    updateModeControls();
}

bool MainWindow::loadImages(const QString &leftPath, const QString &rightPath)
{
    if (!m_pair.loadPair(leftPath, rightPath)) {
        if (!m_pair.info(idiff::ImagePair::Left).loaded)
            m_lastError = m_pair.info(idiff::ImagePair::Left).error;
        else
            m_lastError = m_pair.info(idiff::ImagePair::Right).error;
        refreshInfo();
        return false;
    }
    m_lastError.clear();
    const QString leftName = QFileInfo(leftPath).fileName();
    const QString rightName = QFileInfo(rightPath).fileName();
    setWindowTitle(tr("TortoiseIDiff — %1 / %2").arg(leftName, rightName));
    m_view->setImagePair(&m_pair);
    refreshInfo();
    return true;
}

void MainWindow::refreshInfo()
{
    m_infoLeft->setText(describeSide(tr("Left"), m_pair.info(idiff::ImagePair::Left)));
    m_infoRight->setText(describeSide(tr("Right"), m_pair.info(idiff::ImagePair::Right)));
    if (m_pair.isLoaded(idiff::ImagePair::Left) && m_pair.isLoaded(idiff::ImagePair::Right)) {
        m_infoSummary->setText(
            m_pair.samePixelSize()
                ? tr("Dimensions match.")
                : tr("Dimension mismatch: %1 x %2 vs %3 x %4")
                      .arg(m_pair.info(idiff::ImagePair::Left).size.width())
                      .arg(m_pair.info(idiff::ImagePair::Left).size.height())
                      .arg(m_pair.info(idiff::ImagePair::Right).size.width())
                      .arg(m_pair.info(idiff::ImagePair::Right).size.height()));
    } else {
        m_infoSummary->clear();
    }
}

void MainWindow::updateModeControls()
{
    const bool overlay = m_view->mode() == CompareView::Mode::Overlay;
    m_alphaBar->setEnabled(overlay && !m_view->blinkEnabled());
    m_overlayAct->setChecked(overlay);
    m_blinkAct->setText(m_view->blinkEnabled() ? tr("Stop &blink") : tr("&Blink"));
}
