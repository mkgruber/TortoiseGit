#pragma once

// CompareView — the image comparison widget of tortoiseidiff.
//
// One widget draws both images with a SHARED zoom/pan transform, so
// side-by-side panning/zooming is synchronized by construction (and the
// overlay mode trivially uses the same transform). Modes:
//   * SideBySide: left and right image in two panes with a divider
//   * Overlay:   alpha-blended overlap (alpha slider) or blink mode
// Transparency is made visible through a checkerboard background.

#include <QWidget>
#include <QTimer>

#include "imagepair.h"

class QMouseEvent;
class QPaintEvent;
class QPainter;
class QResizeEvent;
class QWheelEvent;

class CompareView : public QWidget
{
    Q_OBJECT

public:
    enum class Mode { SideBySide, Overlay };

    explicit CompareView(QWidget *parent = nullptr);

    void setImagePair(idiff::ImagePair *pair); // not owned; nullptr clears
    idiff::ImagePair *imagePair() const { return m_pair; }

    Mode mode() const { return m_mode; }
    void setMode(Mode mode); // switching to SideBySide disables blink

    qreal zoom() const { return m_zoom; }
    void setZoom(qreal factor);
    void zoomIn() { setZoom(m_zoom * 1.25); }
    void zoomOut() { setZoom(m_zoom / 1.25); }
    void zoomFit();
    bool isFitted() const { return m_fitted; }

    QPoint panOffset() const { return m_pan; }

    int alpha() const { return m_alpha; }
    /// Overlay blend: 100 = only the left image, 0 = only the right image.
    void setAlpha(int percent);

    bool blinkEnabled() const { return m_blink; }
    /// Enabling blink forces Overlay mode; disabling it stops the timer.
    void setBlinkEnabled(bool on);

    QSize minimumSizeHint() const override { return QSize(400, 300); }

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QRect leftPaneRect() const;
    QRect rightPaneRect() const;
    QRect overlayPaneRect() const;
    QRectF imageRect(const QRect &pane, const QSize &imageSize) const;
    void drawCheckerboard(QPainter &painter, const QRect &rect);
    void drawSide(QPainter &painter, idiff::ImagePair::Side side, const QRect &pane);
    void stopBlinkTimer();

    idiff::ImagePair *m_pair = nullptr;
    Mode m_mode = Mode::SideBySide;
    qreal m_zoom = 1.0;
    bool m_fitted = true;
    QPoint m_pan;
    int m_alpha = 100;
    bool m_blink = false;
    bool m_blinkShowRight = false;
    QTimer *m_blinkTimer = nullptr;
    bool m_dragging = false;
    QPoint m_dragStart;
    QPoint m_panAtDragStart;
};
