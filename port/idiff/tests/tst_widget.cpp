#include <QtTest>
#include <QColor>
#include <QImage>
#include <QPainter>
#include <QPen>
#include <QTemporaryDir>

#include "compareview.h"
#include "mainwindow.h"

// Offscreen widget tests: construct the real MainWindow with generated
// images, show it under QT_QPA_PLATFORM=offscreen, and exercise the
// side-by-side/overlay modes, alpha slider, blink mode and zoom/pan logic.

namespace {

// Generates two deterministic PNGs into dir and returns them via out-params.
bool makePair(QTemporaryDir &dir, QString *leftPath, QString *rightPath)
{
    QImage left(32, 24, QImage::Format_ARGB32);
    left.fill(QColor(200, 40, 40, 255));
    left.setPixel(16, 12, qRgba(0, 0, 0, 0));

    QImage right(32, 24, QImage::Format_ARGB32);
    right.fill(QColor(40, 40, 200, 255));
    QPainter painter(&right);
    painter.setPen(QPen(QColor(255, 255, 255, 255), 2));
    painter.drawLine(0, 0, right.width(), right.height());
    painter.end();

    *leftPath = dir.filePath(QStringLiteral("widget-left.png"));
    *rightPath = dir.filePath(QStringLiteral("widget-right.png"));
    return left.save(*leftPath, "PNG") && right.save(*rightPath, "PNG");
}

} // namespace

class TestIdiffWidget : public QObject
{
    Q_OBJECT

private slots:
    void constructsAndLoadsImages();
    void overlayModeAndAlpha();
    void blinkForcesOverlayAndStops();
    void zoomAndFit();
    void infoPanelReflectsImages();
};

void TestIdiffWidget::constructsAndLoadsImages()
{
    QTemporaryDir dir;
    QString left;
    QString right;
    QVERIFY(makePair(dir, &left, &right));

    MainWindow window;
    QVERIFY(window.loadImages(left, right));
    QVERIFY(window.lastError().isEmpty());
    window.show();

    QCOMPARE(window.view()->mode(), CompareView::Mode::SideBySide);
    QVERIFY(window.pair().isLoaded(idiff::ImagePair::Left));
    QVERIFY(window.pair().isLoaded(idiff::ImagePair::Right));
    QVERIFY(window.pair().samePixelSize());
    QVERIFY(window.windowTitle().contains(QStringLiteral("widget-left.png")));
    QVERIFY(window.windowTitle().contains(QStringLiteral("widget-right.png")));

    QCoreApplication::processEvents();
}

void TestIdiffWidget::overlayModeAndAlpha()
{
    QTemporaryDir dir;
    QString left;
    QString right;
    QVERIFY(makePair(dir, &left, &right));

    MainWindow window;
    QVERIFY(window.loadImages(left, right));
    window.show();
    QCoreApplication::processEvents();

    window.view()->setMode(CompareView::Mode::Overlay);
    QCOMPARE(window.view()->mode(), CompareView::Mode::Overlay);
    QCOMPARE(window.view()->alpha(), 100);

    window.view()->setAlpha(50);
    QCOMPARE(window.view()->alpha(), 50);
    window.view()->setAlpha(-10); // clamped
    QCOMPARE(window.view()->alpha(), 0);
    window.view()->setAlpha(150); // clamped
    QCOMPARE(window.view()->alpha(), 100);

    QCoreApplication::processEvents();

    window.view()->setMode(CompareView::Mode::SideBySide);
    QCOMPARE(window.view()->mode(), CompareView::Mode::SideBySide);
}

void TestIdiffWidget::blinkForcesOverlayAndStops()
{
    QTemporaryDir dir;
    QString left;
    QString right;
    QVERIFY(makePair(dir, &left, &right));

    MainWindow window;
    QVERIFY(window.loadImages(left, right));
    window.show();
    QCoreApplication::processEvents();

    // Blink implies overlay.
    window.view()->setBlinkEnabled(true);
    QVERIFY(window.view()->blinkEnabled());
    QCOMPARE(window.view()->mode(), CompareView::Mode::Overlay);
    QCoreApplication::processEvents();

    // Switching to side-by-side disables blink.
    window.view()->setMode(CompareView::Mode::SideBySide);
    QVERIFY(!window.view()->blinkEnabled());
    QCOMPARE(window.view()->mode(), CompareView::Mode::SideBySide);
    QCoreApplication::processEvents();

    // Blink can be re-enabled and explicitly disabled.
    window.view()->setBlinkEnabled(true);
    QVERIFY(window.view()->blinkEnabled());
    window.view()->setBlinkEnabled(false);
    QVERIFY(!window.view()->blinkEnabled());
    QCOMPARE(window.view()->mode(), CompareView::Mode::Overlay);
}

void TestIdiffWidget::zoomAndFit()
{
    QTemporaryDir dir;
    QString left;
    QString right;
    QVERIFY(makePair(dir, &left, &right));

    MainWindow window;
    QVERIFY(window.loadImages(left, right));
    window.show();
    window.resize(800, 600);
    QCoreApplication::processEvents();

    window.view()->zoomFit();
    QVERIFY(window.view()->isFitted());
    const qreal fitted = window.view()->zoom();

    window.view()->zoomIn();
    QVERIFY(!window.view()->isFitted());
    QVERIFY(window.view()->zoom() > fitted);
    window.view()->zoomOut();
    QVERIFY(qAbs(window.view()->zoom() - fitted) < 0.001);

    // Clamping to sane bounds.
    window.view()->setZoom(0.0);
    QVERIFY(window.view()->zoom() > 0.0);
    window.view()->setZoom(1000.0);
    QVERIFY(window.view()->zoom() < 1000.0);

    window.view()->zoomFit();
    QVERIFY(window.view()->isFitted());
    QCOMPARE(window.view()->panOffset(), QPoint(0, 0));
    QCoreApplication::processEvents();
}

void TestIdiffWidget::infoPanelReflectsImages()
{
    QTemporaryDir dir;
    QString left;
    QString right;
    QVERIFY(makePair(dir, &left, &right));

    MainWindow window;
    QVERIFY(window.loadImages(left, right));
    window.show();
    QCoreApplication::processEvents();

    // Loading different-sized images changes the summary (dimension mismatch).
    QImage big(64, 48, QImage::Format_RGB32);
    big.fill(Qt::green);
    const QString bigPath = dir.filePath(QStringLiteral("big.png"));
    QVERIFY(big.save(bigPath, "PNG"));
    QVERIFY(window.loadImages(left, bigPath));
    QVERIFY(!window.pair().samePixelSize());

    // A failed load is reported through lastError and keeps the window alive.
    const QString missing = dir.filePath(QStringLiteral("missing.png"));
    QVERIFY(!window.loadImages(left, missing));
    QVERIFY(!window.lastError().isEmpty());
    QCoreApplication::processEvents();
}

QTEST_MAIN(TestIdiffWidget)
#include "tst_widget.moc"
