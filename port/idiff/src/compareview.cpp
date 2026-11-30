#include "compareview.h"

#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QResizeEvent>
#include <QWheelEvent>

namespace {

// Alpha-blend slider bounds and blink cadence.
constexpr int kAlphaMin = 0;
constexpr int kAlphaMax = 100;
constexpr int kBlinkIntervalMs = 400;

constexpr qreal kZoomMin = 0.02;
constexpr qreal kZoomMax = 32.0;

QPixmap checkerboardPixmap(bool dark)
{
    // 16x16 tile with 8px squares: the classic transparency indicator.
    QPixmap pm(16, 16);
    QPainter p(&pm);
    const QColor c1 = dark ? QColor(0x35, 0x35, 0x35) : QColor(0xF0, 0xF0, 0xF0);
    const QColor c2 = dark ? QColor(0x50, 0x50, 0x50) : QColor(0xE0, 0xE0, 0xE0);
    p.fillRect(0, 0, 16, 16, c1);
    p.fillRect(0, 0, 8, 8, c2);
    p.fillRect(8, 8, 8, 8, c2);
    return pm;
}

} // namespace

CompareView::CompareView(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(false);
    setCursor(Qt::OpenHandCursor);
    m_blinkTimer = new QTimer(this);
    m_blinkTimer->setInterval(kBlinkIntervalMs);
    connect(m_blinkTimer, &QTimer::timeout, this, [this]() {
        m_blinkShowRight = !m_blinkShowRight;
        update();
    });
}

void CompareView::setImagePair(idiff::ImagePair *pair)
{
    m_pair = pair;
    m_pan = QPoint(0, 0);
    zoomFit();
    update();
}

void CompareView::setMode(Mode mode)
{
    if (m_mode == mode)
        return;
    m_mode = mode;
    if (mode == Mode::SideBySide && m_blink)
        setBlinkEnabled(false);
    update();
}

void CompareView::setZoom(qreal factor)
{
    factor = qBound(kZoomMin, factor, kZoomMax);
    if (qFuzzyCompare(factor, m_zoom))
        return;
    m_zoom = factor;
    m_fitted = false;
    update();
}

void CompareView::zoomFit()
{
    if (!m_pair)
        return;
    qreal fit = kZoomMax;
    bool any = false;
    const QList<QPair<QRect, QSize>> panes = {
        {m_mode == Mode::Overlay ? overlayPaneRect() : leftPaneRect(),
         m_pair->info(idiff::ImagePair::Left).size},
        {m_mode == Mode::Overlay ? overlayPaneRect() : rightPaneRect(),
         m_pair->info(idiff::ImagePair::Right).size},
    };
    for (const auto &entry : panes) {
        const QSize imageSize = entry.second;
        if (!imageSize.isValid() || imageSize.isEmpty())
            continue;
        const QRect pane = entry.first;
        if (pane.width() <= 0 || pane.height() <= 0)
            continue;
        const qreal sx = qreal(pane.width()) / imageSize.width();
        const qreal sy = qreal(pane.height()) / imageSize.height();
        fit = qMin(fit, qMin(sx, sy));
        any = true;
    }
    if (any) {
        m_zoom = qBound(kZoomMin, fit, kZoomMax);
        m_fitted = true;
        m_pan = QPoint(0, 0);
    }
    update();
}

void CompareView::setAlpha(int percent)
{
    m_alpha = qBound(kAlphaMin, percent, kAlphaMax);
    if (m_mode == Mode::Overlay && !m_blink)
        update();
}

void CompareView::setBlinkEnabled(bool on)
{
    if (m_blink == on)
        return;
    if (on && m_mode != Mode::Overlay)
        setMode(Mode::Overlay); // blink alternates the overlapped view
    m_blink = on;
    m_blinkShowRight = false;
    if (m_blink && m_mode == Mode::Overlay)
        m_blinkTimer->start();
    else
        stopBlinkTimer();
    update();
}

void CompareView::stopBlinkTimer()
{
    if (m_blinkTimer->isActive())
        m_blinkTimer->stop();
}

QRect CompareView::leftPaneRect() const
{
    const int w = width() / 2;
    return QRect(0, 0, w, height());
}

QRect CompareView::rightPaneRect() const
{
    const int w = width() / 2;
    return QRect(w, 0, width() - w, height());
}

QRect CompareView::overlayPaneRect() const
{
    return QRect(0, 0, width(), height());
}

QRectF CompareView::imageRect(const QRect &pane, const QSize &imageSize) const
{
    if (!imageSize.isValid() || imageSize.isEmpty())
        return QRectF();
    const qreal w = imageSize.width() * m_zoom;
    const qreal h = imageSize.height() * m_zoom;
    const QPointF topLeft(pane.center().x() - w / 2.0 + m_pan.x(),
                          pane.center().y() - h / 2.0 + m_pan.y());
    return QRectF(topLeft, QSizeF(w, h));
}

void CompareView::drawCheckerboard(QPainter &painter, const QRect &rect)
{
    static const QPixmap light = checkerboardPixmap(false);
    static const QPixmap dark = checkerboardPixmap(true);
    const bool isDark = QGuiApplication::palette().color(QPalette::Window).lightness() < 120;
    painter.fillRect(rect, QBrush(isDark ? dark : light));
}

void CompareView::drawSide(QPainter &painter, idiff::ImagePair::Side side, const QRect &pane)
{
    if (!m_pair || !m_pair->isLoaded(side)) {
        painter.setPen(palette().color(QPalette::PlaceholderText));
        painter.drawText(pane, Qt::AlignCenter, tr("(no image)"));
        return;
    }
    drawCheckerboard(painter, pane);
    painter.save();
    painter.setClipRect(pane);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(imageRect(pane, m_pair->image(side).size()), m_pair->image(side));
    painter.restore();
}

void CompareView::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    if (!m_pair) {
        painter.setPen(palette().color(QPalette::PlaceholderText));
        painter.drawText(rect(), Qt::AlignCenter, tr("No images loaded"));
        return;
    }

    if (m_mode == Mode::Overlay) {
        const QRect pane = overlayPaneRect();
        drawCheckerboard(painter, pane);
        painter.save();
        painter.setClipRect(pane);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        if (m_blink) {
            // Blink: alternate the two images at full opacity.
            const idiff::ImagePair::Side side =
                m_blinkShowRight ? idiff::ImagePair::Right : idiff::ImagePair::Left;
            if (m_pair->isLoaded(side))
                painter.drawImage(imageRect(pane, m_pair->image(side).size()),
                                  m_pair->image(side));
        } else {
            // Alpha blend: alpha = share of the left image.
            if (m_pair->isLoaded(idiff::ImagePair::Right)) {
                painter.setOpacity(qreal(kAlphaMax - m_alpha) / kAlphaMax);
                painter.drawImage(imageRect(pane, m_pair->image(idiff::ImagePair::Right).size()),
                                  m_pair->image(idiff::ImagePair::Right));
            }
            if (m_pair->isLoaded(idiff::ImagePair::Left)) {
                painter.setOpacity(qreal(m_alpha) / kAlphaMax);
                painter.drawImage(imageRect(pane, m_pair->image(idiff::ImagePair::Left).size()),
                                  m_pair->image(idiff::ImagePair::Left));
            }
            painter.setOpacity(1.0);
        }
        painter.restore();
        return;
    }

    // Side-by-side
    drawSide(painter, idiff::ImagePair::Left, leftPaneRect());
    drawSide(painter, idiff::ImagePair::Right, rightPaneRect());
    painter.setPen(palette().color(QPalette::Mid));
    painter.drawLine(width() / 2, 0, width() / 2, height());
}

void CompareView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_fitted)
        zoomFit();
}

void CompareView::wheelEvent(QWheelEvent *event)
{
    const int delta = event->angleDelta().y();
    if (delta > 0)
        zoomIn();
    else if (delta < 0)
        zoomOut();
    event->accept();
}

void CompareView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_dragStart = event->pos();
        m_panAtDragStart = m_pan;
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void CompareView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging) {
        m_pan = m_panAtDragStart + (event->pos() - m_dragStart);
        m_fitted = false;
        update();
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void CompareView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        setCursor(Qt::OpenHandCursor);
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}
