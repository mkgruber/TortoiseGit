#pragma once

// AuthorColors — stable author → color mapping for the blame view.
//
// The same author name always gets the same color, across runs and
// machines: the hash is a plain FNV-1a over the UTF-8 bytes of the author
// name (never qHash, whose seed is randomized per process).
// Colors are chosen dark enough to stay readable on a white background
// (mirroring the author coloring of upstream TortoiseGitBlame).

#include <QColor>
#include <QString>

namespace blame {

class AuthorColors
{
public:
    /// Text color for the author/commit columns (readable on white).
    static QColor textColor(const QString &author);
    /// Pastel background swatch for the info panel (same hue family).
    static QColor swatchColor(const QString &author);

private:
    static quint32 fnv1a(const QString &author);
};

} // namespace blame
