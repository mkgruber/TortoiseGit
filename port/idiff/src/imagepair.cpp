#include "imagepair.h"

#include <QFileInfo>
#include <QImageReader>

namespace idiff {

bool ImagePair::load(Side side, const QString &path)
{
    ImageInfo &inf = m_info[side];
    inf = ImageInfo();
    inf.path = path;

    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile()) {
        inf.error = QStringLiteral("'%1' does not exist").arg(path);
        return false;
    }
    inf.fileSizeBytes = fi.size();

    QImageReader reader(path);
    const QByteArray format = reader.format(); // must be read before read()
    QImage img = reader.read();
    if (img.isNull()) {
        inf.error = QStringLiteral("'%1': %2").arg(path, reader.errorString());
        return false;
    }
    m_images[side] = img;
    inf.size = img.size();
    inf.format = format;
    inf.hasAlpha = img.hasAlphaChannel();
    inf.loaded = true;
    return true;
}

bool ImagePair::loadPair(const QString &leftPath, const QString &rightPath)
{
    const bool leftOk = load(Left, leftPath);
    const bool rightOk = load(Right, rightPath);
    return leftOk && rightOk;
}

bool ImagePair::samePixelSize() const
{
    return m_info[Left].loaded && m_info[Right].loaded
        && m_info[Left].size == m_info[Right].size;
}

QSize ImagePair::maxSize() const
{
    QSize result;
    if (m_info[Left].loaded)
        result = result.expandedTo(m_images[Left].size());
    if (m_info[Right].loaded)
        result = result.expandedTo(m_images[Right].size());
    return result;
}

} // namespace idiff
