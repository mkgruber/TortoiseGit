#pragma once

// mergeio — byte-exact file reading and writing for tortoisemerge.
//
// Reading rules (inputs base/mine/theirs):
//   * unreadable file → error
//   * a NUL byte anywhere → binary → the caller must refuse to merge
//     (no binary merging; git itself refuses as well)
//   * valid UTF-8 → decoded as UTF-8; otherwise the bytes are decoded
//     Latin-1 (1:1 byte/character) so any file survives a load/edit/save
//     round trip unchanged. The session-wide flag is decided by the loader
//     (all inputs valid UTF-8 → UTF-8, else Latin-1 for everything).
//
// Writing rules (the resolution, <merged>):
//   * written atomically (QSaveFile: no truncated result on failure)
//   * UTF-8 or Latin-1 per the session flag
//   * LF or CRLF per the session's EolStyle: the editor content is
//     LF-normalized, CRLF is re-applied on write (CRLF files round-trip
//     byte-identically that way); lone '\r' bytes cannot be represented
//     in the Qt text editor and are dropped on save.

#include <QByteArray>
#include <QString>
#include <QStringList>

#include "mergemodel.h"

namespace merge {

struct FileContent
{
    QByteArray bytes;     ///< raw file bytes
    QString text;         ///< decoded content (UTF-8 or Latin-1)
    bool binary = false;  ///< contains a NUL byte
    bool utf8 = true;     ///< false → text was decoded Latin-1
    QString error;        ///< non-empty → read failed

    /// splitLines(text) — verbatim lines ('\r' kept as content).
    QStringList lines() const;
};

/// Reads a file; sets fc.error and returns it (via the error field) when
/// the file cannot be read. Never touches the network; path must exist.
FileContent readFile(const QString &path);

/// Writes LF-normalized text with the given line-ending style and encoding.
/// Returns false and fills *error on failure (commit failures included).
bool writeFile(const QString &path, const QString &normalizedText, EolStyle eol,
               bool utf8, QString *error);

/// CR/LF pairs collapsed to LF — normalization used for editor pane
/// content. (The write path applies the session EolStyle; see the writing
/// rules above for how CR bytes are handled end to end.)
QString normalizeEol(const QString &text);

} // namespace merge
