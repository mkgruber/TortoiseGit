// tortoiseidiff — cross-platform TortoiseIDiff (image diff).
//
// Launcher contract (ROADMAP-PHASE2.md section 5.3):
//   tortoiseidiff <left> <right>   compare two images (relative/absolute)
//   tortoiseidiff                  no arguments: pick both via file dialogs
//   tortoiseidiff <left>           left is fixed, right is picked via dialog
// Exit codes: 0 ok, 1 input error (bad/cancelled images), 2 usage error.
//
// `--selftest [<left> <right>]` is an internal test hook: with no files it
// generates a PNG pair via QImage, loads them, renders the window offscreen
// and prints an info summary instead of running the event loop (no dialogs).

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QMessageBox>
#include <QPainter>
#include <QTemporaryDir>
#include <QTextStream>

#include "compareview.h"
#include "imagepair.h"
#include "mainwindow.h"

#ifndef TORTOISEIDIFF_VERSION
#define TORTOISEIDIFF_VERSION "0.1.0"
#endif

namespace {

const char kImageFilter[] =
    "Images (*.png *.jpg *.jpeg *.bmp *.webp *.gif *.tif *.tiff);;All files (*)";

void printUsage()
{
    QTextStream out(stdout);
    out << "Usage: tortoiseidiff [<left> <right>]\n"
        << "  Compares two images side-by-side / alpha-blended (TortoiseIDiff).\n"
        << "  With no arguments both images are picked via file dialogs;\n"
        << "  with one argument the right image is picked via a dialog.\n\n"
        << "Options:\n"
        << "  --help                    show this help\n"
        << "  --version                 show version information\n"
        << "  --selftest [<left> <right>] internal: load + render offscreen, print info\n\n"
        << "Exit codes: 0 ok, 1 input error, 2 usage error.\n";
}

// Generates a deterministic PNG pair in dir: a red-ish image with a fully
// transparent hole, and a blue-ish image with a white diagonal stroke.
bool generateTestImages(const QString &dir, QString *leftPath, QString *rightPath)
{
    QImage left(32, 24, QImage::Format_ARGB32);
    left.fill(QColor(200, 40, 40, 255));
    for (int y = 8; y < 16; ++y)
        for (int x = 12; x < 20; ++x)
            left.setPixel(x, y, qRgba(0, 0, 0, 0));

    QImage right(32, 24, QImage::Format_ARGB32);
    right.fill(QColor(40, 40, 200, 255));
    QPainter painter(&right);
    painter.setPen(QPen(QColor(255, 255, 255, 255), 2));
    painter.drawLine(0, 0, right.width(), right.height());
    painter.end();

    *leftPath = QDir(dir).filePath(QStringLiteral("idiff-left.png"));
    *rightPath = QDir(dir).filePath(QStringLiteral("idiff-right.png"));
    return left.save(*leftPath, "PNG") && right.save(*rightPath, "PNG");
}

int runSelftest(const QStringList &paths)
{
    QString leftPath;
    QString rightPath;
    bool generated = false;
    QTemporaryDir tempDir;

    if (paths.isEmpty()) {
        if (!tempDir.isValid() || !generateTestImages(tempDir.path(), &leftPath, &rightPath)) {
            QTextStream(stdout) << "idiff-selftest: ERROR: cannot generate test images\n";
            return 1;
        }
        generated = true;
    } else {
        leftPath = paths.at(0);
        rightPath = paths.at(1);
    }

    MainWindow window;
    if (!window.loadImages(leftPath, rightPath)) {
        QTextStream(stdout) << "idiff-selftest: ERROR: " << window.lastError() << "\n";
        return 1;
    }
    window.show();
    for (int k = 0; k < 3; ++k)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);

    // Exercise the modes offscreen: overlay + alpha blend, blink, zoom.
    CompareView *view = window.view();
    view->setMode(CompareView::Mode::Overlay);
    view->setAlpha(50);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    view->setBlinkEnabled(true);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    view->setBlinkEnabled(false);
    view->zoomIn();
    view->zoomOut();
    view->zoomFit();
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);

    const idiff::ImagePair &pair = window.pair();
    const auto &li = pair.info(idiff::ImagePair::Left);
    const auto &ri = pair.info(idiff::ImagePair::Right);
    QTextStream out(stdout);
    out << "idiff-selftest: left=\"" << li.path << "\" size=" << li.size.width() << "x"
        << li.size.height() << " format=" << li.format << " bytes=" << li.fileSizeBytes
        << " alpha=" << (li.hasAlpha ? "yes" : "no") << "\n";
    out << "idiff-selftest: right=\"" << ri.path << "\" size=" << ri.size.width() << "x"
        << ri.size.height() << " format=" << ri.format << " bytes=" << ri.fileSizeBytes
        << " alpha=" << (ri.hasAlpha ? "yes" : "no") << "\n";
    out << "idiff-selftest: sameSize=" << (pair.samePixelSize() ? "true" : "false")
        << " overlay=ok blink=ok zoom=" << view->zoom() << "\n";
    out << "idiff-selftest: generated=" << (generated ? "true" : "false") << "\n";
    return 0;
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("tortoiseidiff"));
    QApplication::setApplicationVersion(QLatin1String(TORTOISEIDIFF_VERSION));
    QApplication::setOrganizationName(QStringLiteral("TortoiseGit"));

    QStringList args;
    for (int k = 1; k < argc; ++k)
        args.append(QString::fromLocal8Bit(argv[k]));

    QStringList positional;
    bool selftest = false;
    for (const QString &arg : args) {
        if (arg == QLatin1String("--help") || arg == QLatin1String("-h")) {
            printUsage();
            return 0;
        }
        if (arg == QLatin1String("--version")) {
            QTextStream(stdout) << "tortoiseidiff " << TORTOISEIDIFF_VERSION << "\n";
            return 0;
        }
        if (arg == QLatin1String("--selftest")) {
            selftest = true;
            continue;
        }
        if (arg.startsWith(QLatin1Char('-'))) {
            QTextStream(stderr) << "tortoiseidiff: unknown option '" << arg << "'\n";
            printUsage();
            return 2;
        }
        positional.append(arg);
    }

    if (selftest) {
        if (positional.size() == 1 || positional.size() > 2) {
            QTextStream(stderr) << "tortoiseidiff: --selftest takes no or two files\n";
            return 2;
        }
        return runSelftest(positional);
    }

    if (positional.size() > 2) {
        QTextStream(stderr) << "tortoiseidiff: at most two images can be given\n";
        return 2;
    }

    QString leftPath;
    QString rightPath;
    if (positional.size() == 2) {
        leftPath = positional.at(0);
        rightPath = positional.at(1);
    } else if (positional.size() == 1) {
        leftPath = positional.at(0);
        rightPath = QFileDialog::getOpenFileName(nullptr, QStringLiteral("Choose right image"),
                                                 QFileInfo(leftPath).absolutePath(),
                                                 QLatin1String(kImageFilter));
        if (rightPath.isEmpty())
            return 0; // user cancelled the picker
    } else {
        leftPath = QFileDialog::getOpenFileName(nullptr, QStringLiteral("Choose left image"),
                                                QString(), QLatin1String(kImageFilter));
        if (leftPath.isEmpty())
            return 0;
        rightPath = QFileDialog::getOpenFileName(nullptr, QStringLiteral("Choose right image"),
                                                 QFileInfo(leftPath).absolutePath(),
                                                 QLatin1String(kImageFilter));
        if (rightPath.isEmpty())
            return 0;
    }

    MainWindow window;
    if (!window.loadImages(leftPath, rightPath)) {
        QMessageBox::critical(nullptr, QStringLiteral("tortoiseidiff"), window.lastError());
        return 1;
    }
    window.show();
    return app.exec();
}
