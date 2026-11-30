#include "authorcolors.h"

namespace blame {

quint32 AuthorColors::fnv1a(const QString &author)
{
    const QByteArray utf8 = author.toUtf8();
    quint32 hash = 2166136261u;
    for (char c : utf8) {
        hash ^= quint32(quint8(c));
        hash *= 16777619u;
    }
    return hash;
}

QColor AuthorColors::textColor(const QString &author)
{
    const quint32 hash = fnv1a(author);
    const int hue = int(hash % 360);
    const int saturation = 150 + int((hash >> 8) % 60);
    const int lightness = 90 + int((hash >> 16) % 60);
    return QColor::fromHsl(hue, saturation, lightness);
}

QColor AuthorColors::swatchColor(const QString &author)
{
    const quint32 hash = fnv1a(author);
    const int hue = int(hash % 360);
    return QColor::fromHsl(hue, 180, 205);
}

} // namespace blame
