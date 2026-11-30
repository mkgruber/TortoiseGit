#include <QtTest>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>

#include "imagepair.h"

using namespace idiff;

// Headless tests for the ImagePair model. All images are generated at
// runtime via QImage into a temp dir (hermetic — nothing is fetched or
// committed); load failures must set error strings and never crash.

namespace {

// The helpers return an empty string on failure (QVERIFY cannot `return;`
// from a QString-returning function); callers assert non-emptiness.

QString writeImage(QTemporaryDir &dir, const QString &name, const QImage &image,
                   const char *format)
{
    const QString path = dir.filePath(name);
    if (!image.save(path, format))
        return QString();
    return path;
}

QString writeBytes(QTemporaryDir &dir, const QString &name, const char *data)
{
    const QString path = dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return QString();
    file.write(data);
    file.close();
    return path;
}

QImage solidImage(const QSize &size, const QColor &color, bool withAlphaHole)
{
    QImage image(size, withAlphaHole ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    image.fill(color);
    if (withAlphaHole)
        image.setPixel(size.width() / 2, size.height() / 2, qRgba(0, 0, 0, 0));
    return image;
}

} // namespace

class TestImagePair : public QObject
{
    Q_OBJECT

private slots:
    void loadsGeneratedPng();
    void alphaFlagReflectsImage();
    void bmpRoundTrip();
    void corruptFileFails();
    void missingFileFails();
    void loadPairSemantics();
    void samePixelSize();
    void maxSizeUnion();
};

void TestImagePair::loadsGeneratedPng()
{
    QTemporaryDir dir;
    const QString path =
        writeImage(dir, QStringLiteral("left.png"),
                   solidImage(QSize(20, 10), QColor(255, 0, 255), false), "PNG");
    QVERIFY2(!path.isEmpty(), "test image could not be written");

    ImagePair pair;
    QVERIFY(pair.load(ImagePair::Left, path));
    QVERIFY(pair.isLoaded(ImagePair::Left));
    QCOMPARE(pair.info(ImagePair::Left).size, QSize(20, 10));
    QCOMPARE(pair.info(ImagePair::Left).format, QByteArray("png"));
    QVERIFY(pair.info(ImagePair::Left).fileSizeBytes > 0);
    QVERIFY(pair.info(ImagePair::Left).error.isEmpty());
    QVERIFY(!pair.image(ImagePair::Left).isNull());
    QVERIFY(!pair.isLoaded(ImagePair::Right)); // the other side is untouched
}

void TestImagePair::alphaFlagReflectsImage()
{
    QTemporaryDir dir;
    const QString opaquePath =
        writeImage(dir, QStringLiteral("opaque.png"),
                   solidImage(QSize(8, 8), QColor(10, 20, 30), false), "PNG");
    const QString alphaPath =
        writeImage(dir, QStringLiteral("alpha.png"),
                   solidImage(QSize(8, 8), QColor(10, 20, 30), true), "PNG");
    QVERIFY2(!opaquePath.isEmpty() && !alphaPath.isEmpty(), "test images not written");

    ImagePair pair;
    QVERIFY(pair.load(ImagePair::Left, opaquePath));
    QVERIFY(pair.load(ImagePair::Right, alphaPath));
    QVERIFY(!pair.info(ImagePair::Left).hasAlpha);
    QVERIFY(pair.info(ImagePair::Right).hasAlpha);
}

void TestImagePair::bmpRoundTrip()
{
    QTemporaryDir dir;
    const QString path =
        writeImage(dir, QStringLiteral("img.bmp"),
                   solidImage(QSize(6, 4), QColor(1, 2, 3), false), "BMP");
    QVERIFY2(!path.isEmpty(), "test image could not be written");

    ImagePair pair;
    QVERIFY(pair.load(ImagePair::Left, path));
    QCOMPARE(pair.info(ImagePair::Left).format, QByteArray("bmp"));
    QCOMPARE(pair.info(ImagePair::Left).size, QSize(6, 4));
}

void TestImagePair::corruptFileFails()
{
    QTemporaryDir dir;
    const QString path =
        writeBytes(dir, QStringLiteral("corrupt.png"), "this is definitely not a png");
    QVERIFY2(!path.isEmpty(), "test file could not be written");

    ImagePair pair;
    QVERIFY(!pair.load(ImagePair::Left, path));
    QVERIFY(!pair.isLoaded(ImagePair::Left));
    QVERIFY(!pair.info(ImagePair::Left).error.isEmpty());
    QVERIFY(pair.image(ImagePair::Left).isNull());
}

void TestImagePair::missingFileFails()
{
    QTemporaryDir dir;
    ImagePair pair;
    QVERIFY(!pair.load(ImagePair::Left, dir.filePath(QStringLiteral("missing.png"))));
    QVERIFY(!pair.isLoaded(ImagePair::Left));
    QVERIFY(!pair.info(ImagePair::Left).error.isEmpty());
    QVERIFY(pair.info(ImagePair::Left).error.contains(QStringLiteral("does not exist")));
}

void TestImagePair::loadPairSemantics()
{
    QTemporaryDir dir;
    const QString good =
        writeImage(dir, QStringLiteral("good.png"),
                   solidImage(QSize(10, 10), Qt::black, false), "PNG");
    const QString bad = writeBytes(dir, QStringLiteral("bad.png"), "junk");
    QVERIFY2(!good.isEmpty() && !bad.isEmpty(), "test files not written");

    ImagePair pair;
    QVERIFY(pair.loadPair(good, good));
    QVERIFY(pair.isLoaded(ImagePair::Left));
    QVERIFY(pair.isLoaded(ImagePair::Right));

    ImagePair half;
    QVERIFY(!half.loadPair(good, bad));
    QVERIFY(half.isLoaded(ImagePair::Left)); // the good side still loads
    QVERIFY(!half.isLoaded(ImagePair::Right));
    QVERIFY(!half.info(ImagePair::Right).error.isEmpty());
}

void TestImagePair::samePixelSize()
{
    QTemporaryDir dir;
    const QString pa =
        writeImage(dir, QStringLiteral("a.png"),
                   solidImage(QSize(20, 10), Qt::black, false), "PNG");
    const QString pb =
        writeImage(dir, QStringLiteral("b.png"),
                   solidImage(QSize(20, 10), Qt::white, false), "PNG");
    const QString pc =
        writeImage(dir, QStringLiteral("c.png"),
                   solidImage(QSize(30, 10), Qt::black, false), "PNG");
    QVERIFY2(!pa.isEmpty() && !pb.isEmpty() && !pc.isEmpty(), "test images not written");

    ImagePair equal;
    QVERIFY(equal.loadPair(pa, pb));
    QVERIFY(equal.samePixelSize());

    ImagePair differing;
    QVERIFY(differing.loadPair(pa, pc));
    QVERIFY(!differing.samePixelSize());
}

void TestImagePair::maxSizeUnion()
{
    QTemporaryDir dir;
    const QString pa =
        writeImage(dir, QStringLiteral("a.png"),
                   solidImage(QSize(20, 10), Qt::black, false), "PNG");
    const QString pb =
        writeImage(dir, QStringLiteral("b.png"),
                   solidImage(QSize(30, 4), Qt::black, false), "PNG");
    QVERIFY2(!pa.isEmpty() && !pb.isEmpty(), "test images not written");

    ImagePair pair;
    QVERIFY(pair.loadPair(pa, pb));
    QCOMPARE(pair.maxSize(), QSize(30, 10));
}

QTEST_MAIN(TestImagePair)
#include "tst_imagepair.moc"
