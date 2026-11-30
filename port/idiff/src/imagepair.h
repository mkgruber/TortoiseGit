#pragma once

// ImagePair — headless model for tortoiseidiff (TortoiseIDiff port).
//
// Loads and describes the two compared images. No widget dependency: the
// class is loadable in any tool or test binary (TASK-PHASE2: "Widget logic
// separated from a small ImagePair model (loadable headless for tests)").
//
// Formats are whatever the Qt image plugins provide (png/jpg/bmp/webp as
// available on the system). Load failures never throw; they set
// ImageInfo::error and leave the side unloaded.

#include <QImage>
#include <QSize>
#include <QString>

namespace idiff {

class ImagePair
{
public:
    enum Side { Left = 0, Right = 1 };

    struct ImageInfo {
        QString path;
        QSize size;              ///< pixel dimensions
        QByteArray format;       ///< e.g. "png", "bmp" (QImageReader format)
        qint64 fileSizeBytes = 0;
        bool hasAlpha = false;
        bool loaded = false;
        QString error;           ///< empty when loaded
    };

    /// Loads one side. Returns false on any failure (info().error set).
    bool load(Side side, const QString &path);
    /// Loads both sides; false if either fails (check info(side).error).
    bool loadPair(const QString &leftPath, const QString &rightPath);

    bool isLoaded(Side side) const { return m_info[side].loaded; }
    const QImage &image(Side side) const { return m_images[side]; }
    const ImageInfo &info(Side side) const { return m_info[side]; }

    bool samePixelSize() const;  ///< both loaded and dimensions equal
    QSize maxSize() const;       ///< union of both sizes

private:
    QImage m_images[2];
    ImageInfo m_info[2];
};

} // namespace idiff
