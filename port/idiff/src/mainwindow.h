#pragma once

// MainWindow for tortoiseidiff: mode buttons (side-by-side / overlay / blink),
// alpha slider, zoom controls and the image info panel.

#include <QMainWindow>

#include "imagepair.h"

class CompareView;
class QLabel;
class QDockWidget;
class QAction;
class QSlider;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

    /// Loads both images. Returns false with lastError() set when either
    /// side fails to load.
    bool loadImages(const QString &leftPath, const QString &rightPath);

    const idiff::ImagePair &pair() const { return m_pair; }
    QString lastError() const { return m_lastError; }

    /// CompareView accessor (used by the offscreen widget tests).
    CompareView *view() const { return m_view; }

private:
    void buildUi();
    void refreshInfo();
    void updateModeControls();

    idiff::ImagePair m_pair;
    QString m_lastError;

    CompareView *m_view = nullptr;
    QAction *m_overlayAct = nullptr;
    QAction *m_blinkAct = nullptr;
    QWidget *m_alphaBar = nullptr;
    QSlider *m_alphaSlider = nullptr;
    QLabel *m_alphaValue = nullptr;
    QDockWidget *m_infoDock = nullptr;
    QLabel *m_infoLeft = nullptr;
    QLabel *m_infoRight = nullptr;
    QLabel *m_infoSummary = nullptr;
};
