#pragma once

// MergeModel — headless diff3 conflict parser + resolution composer for
// tortoisemerge.
//
// The merge engine is git itself (mirroring the port's git-CLI architecture,
// no vendored diff libraries): `git merge-file -p --diff3 --marker-size=<n>
// -L <mine> -L <base> -L <theirs> <mine> <base> <theirs>` produces a merged
// result whose real conflicts are marked with diff3 conflict blocks, and
// this class turns that raw output into a region model. It has no widget
// and no git dependency — it is fully headless-testable.
//
// The diff3 block format as emitted by git (verified against git 2.47):
//   <<<<<<< <mine-label>        (markerSize '<' characters + optional label)
//   <mine lines>
//   ||||||| <base-label>        (--diff3: the common-ancestor section)
//   <base lines>
//   =======                     (exactly markerSize '=' characters)
//   <theirs lines>
//   >>>>>>> <theirs-label>
// Markers are parsed STRICTLY: a marker line is exactly markerSize
// repetitions of its character at the start of the line (one trailing
// '\r' tolerated for CRLF input files — git writes markers with the
// content's line-ending style). Anything else is content, so the marker
// size must be chosen collision-free against the input files
// (MergeRunner::chooseMarkerSize) — git's own output can then never be
// ambiguous.
//
// The model keeps every line verbatim (including any trailing '\r' from
// CRLF files), so for a freshly parsed model with all conflicts unresolved,
// mergedText() reproduces the raw git output byte for byte (modulo the
// final-newline rule), and CRLF files survive a load/resolve/save round
// trip.

#include <QString>
#include <QStringList>
#include <QVector>

namespace merge {

enum class Resolution
{
    Unresolved,
    Mine,
    Theirs,
    Base,
    Manual
};

/// Lower-case stable name ("unresolved", "mine", "theirs", "base", "manual").
QString resolutionName(Resolution resolution);

/// Output line-ending style, decided from the dominant style of the raw
/// git merge output. Mixed files keep their per-line endings inside the
/// model; this is the style used when writing the final resolution.
enum class EolStyle
{
    Lf,
    Crlf
};

/// One conflict block from the merge result. All line lists are verbatim
/// (a line may carry a trailing '\r'); line indices are 0-based.
struct Conflict
{
    int index = 0;              ///< 0-based, in file order
    int rawStart = 0;          ///< line of '<<<<<<<' in the raw merge output
    QString mineLabel;         ///< label after '<<<<<<<' (empty if none)
    QString baseLabel;         ///< label after '|||||||' (empty if absent)
    QString theirsLabel;       ///< label after '>>>>>>>'
    QStringList mineLines;     ///< the mine section, verbatim
    QStringList baseLines;     ///< the base section, verbatim (may be empty)
    QStringList theirsLines;  ///< the theirs section, verbatim
    QStringList rawBlock;      ///< the whole marker block, verbatim
    Resolution resolution = Resolution::Unresolved;
    QStringList manualLines;   ///< only used while resolution == Manual
};

class MergeModel
{
public:
    /// Splits text into lines. A trailing '\n' produces no extra empty line
    /// (reported through *endsWithNewline); '\r' stays part of the line.
    static QStringList splitLines(const QString &text, bool *endsWithNewline = nullptr);

    /// True if the line starts with markerSize consecutive occurrences of
    /// markerChar (one trailing '\r' tolerated). The strict marker test.
    static bool isMarkerLine(const QString &line, QChar markerChar, int markerSize);

    /// Parses one full conflict block (lines[0] is the '<<<<<<<' marker, the
    /// last line the '>>>>>>>' marker). Fills labels, sections and rawBlock;
    /// resolution stays Unresolved. Returns false and a message on malformed
    /// structure (missing '=======', '|||||||' after '=======', ...).
    static bool parseBlock(const QStringList &blockLines, int markerSize,
                           Conflict *out, QString *error);

    /// Viewer convenience: extracts the three sections of one block.
    static bool parseBlock(const QStringList &blockLines, int markerSize,
                           QStringList *mineLines, QStringList *baseLines,
                           QStringList *theirsLines, QString *error);

    /// Parses the complete raw output of git merge-file. Returns false and
    /// a message on structural problems (stray or unterminated markers);
    /// never crashes. On success the model reproduces the raw output via
    /// mergedText() while all conflicts are unresolved.
    static bool parse(const QString &raw, int markerSize, MergeModel *out,
                      QString *error);

    int conflictCount() const { return m_conflicts.size(); }
    int unresolvedCount() const;
    bool isClean() const { return m_conflicts.isEmpty(); }
    bool allResolved() const;
    const Conflict &conflict(int index) const { return m_conflicts.at(index); }

    void setResolution(int index, Resolution resolution);
    void setManualLines(int index, const QStringList &lines); ///< implies Manual
    Resolution resolution(int index) const { return m_conflicts.at(index).resolution; }

    /// The composed merged output: auto-merged context plus, per conflict,
    /// its chosen side (raw marker block while Unresolved, manualLines while
    /// Manual). Reproduces the raw git output for a freshly parsed model.
    QString mergedText() const;
    /// mergedText() with all CR/LF pairs collapsed to LF — editor content.
    QString normalizedMergedText() const;

    EolStyle eolStyle() const { return m_eol; }
    int markerSize() const { return m_markerSize; }
    bool endsWithNewline() const { return m_finalNewline; }

    /// Finds sectionLines inside originalLines as a contiguous run, starting
    /// the search at fromLine. Returns the run start (0-based) or -1. An
    /// empty section never matches. Comparison tolerates one trailing '\r'
    /// on either side (pane content is LF-normalized, originals may be CRLF).
    /// Used to highlight conflict regions in the read-only panes: a conflict
    /// section is a contiguous run of the original file.
    static int findSpanStart(const QStringList &originalLines,
                             const QStringList &sectionLines, int fromLine);

private:
    struct Piece
    {
        bool isConflict = false;
        int conflictIndex = -1;   ///< valid when isConflict
        QStringList lines;        ///< verbatim content (valid when !isConflict)
    };

    QVector<Piece> m_pieces;
    QVector<Conflict> m_conflicts;
    int m_markerSize = 7;
    bool m_finalNewline = true;
    EolStyle m_eol = EolStyle::Lf;
};

/// Everything the loader assembled and the viewer needs: input paths,
/// pane texts, the parsed model and the parameters for writing the result.
struct MergeSession
{
    QString minePath;
    QString basePath;          ///< empty in 2-way mode
    QString theirsPath;
    QString mergedPath;
    bool twoWay = false;

    QString mineText;          ///< normalized (LF) pane texts
    QString baseText;
    QString theirsText;
    QStringList mineLines;     ///< normalized line lists of the panes
    QStringList baseLines;
    QStringList theirsLines;

    MergeModel model;          ///< parsed git merge-file result
    int markerSize = 7;        ///< collision-free marker size actually used
    EolStyle eolStyle = EolStyle::Lf;
    bool utf8 = true;          ///< false: all files decoded/encoded Latin-1
    int gitConflictCount = 0;  ///< exit code of git merge-file (informational)
    QString mineLabel;         ///< marker labels (file name or "base")
    QString baseLabel;
    QString theirsLabel;
};

} // namespace merge
