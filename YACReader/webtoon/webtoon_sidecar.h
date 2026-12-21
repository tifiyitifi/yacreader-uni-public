#ifndef WEBTOON_SIDECAR_H
#define WEBTOON_SIDECAR_H

#include "webtoon_background.h"
#include "webtoon_state.h"

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QPoint>
#include <QSize>
#include <QString>
#include <QVector>

namespace Webtoon {

// The cut data of one comic, in a text file next to the comic itself:
//
//     book-a.cbz  ->  book-a.cbz.ywc.json
//
// The library database keeps the same measurement, but it belongs to one library
// on one machine: a book that is moved, copied to another computer or taken out
// of its library keeps nothing. This file travels with the comic, any JSON parser
// can read it, and it holds the cuts the book was last read with, so the data a
// real library produces can be used to check the cutting rule against it.
//
// One file, no companion: the measurement is a large blob (6 to 15 MB for a
// thousand pages), so it is only embedded, base64, when the reader asks for it.
// Without it the cuts can still be shown; the pages are measured again when a
// setting makes the book need a new cut.
namespace Sidecar {

// Bump when the layout of the file changes in a way an older build must not read.
// A file of a newer version is left alone: this build does not know what it would
// lose by rewriting it.
constexpr int kFormatVersion = 1;
constexpr const char *kFormatName = "yacreader-webtoon-cuts";
// `<comic file name>.ywc.json`, e.g. `book-a.cbz.ywc.json`. The whole name is
// kept, extension included, so `a.cbz` and `a.pdf` in one folder do not share a
// file, and a folder comic is named after the folder.
constexpr const char *kFileSuffix = ".ywc.json";

// The settings the cuts were made under. They are stored so a file can be read
// years later without guessing which page height the reader had, and so a cut can
// be explained (or reproduced) from the file alone.
struct Settings {
    GapMode gapMode = GapMode::Compress;
    int bandDrift = 3;
    GapMarginMode gapMarginMode = GapMarginMode::Fixed;
    int gapMarginPixels = 5;
    qreal gapMarginPercent = 2.0;
    qreal pageAspect = 2.0;
    qreal minPanelAspect = 0.5;
    qreal widthTolerance = 0.02;
    // How far a page may pass the aspect limit to keep a line of dialogue with
    // its picture. A table cut with another allowance is another table (I27).
    qreal dialogueOvershoot = 0.25;
};

// The settings a cut table depends on, as the slicer reads them. The measurement
// settings (`bandDrift`) are not part of it: they decide which rows were called
// blanks, and the table already holds the answer.
SliceSettings sliceSettingsOf(const Settings &settings);

// The identity of the comic the file describes. `fileName` is the base name only:
// the file carries no absolute path, so a book and its cut data stay together when
// the folder is moved.
struct Comic {
    QString fileName;
    qint64 size = 0;
    // The hash the library stores in `comic_info.hash`, so the same book has the
    // same identity in both places: SHA-1 of the first 512 KB followed by the size
    // in bytes. A folder comic has no first bytes; see `identityFor`.
    QString identity;
};

// A seam, answered by the reader (`Document::seams`) or measured by the machine
// (`Document::machineSeams`): 1 joined, 0 or 2 apart, -1 not measured. `page` is
// the lower of the two pages, 1-based: a mark on page 17 says whether page 18
// continues page 17, the same way the reader counts pages. A seam the reader left
// alone has no `seams` entry; the measurement is what decides it, and that answer
// is in `machineSeams`.
struct SeamMark {
    int page = 1;
    qint8 value = 1;
};

// One virtual page of the book, as the bands it shows in reading order: a source
// page and the rows of it, in stored pixels, `bottom` exclusive. A page that joins
// the end of one file page with the top of the next has two bands.
struct Cut {
    int virtualPage = 1; // 1-based, the number the reader sees
    QVector<Slice> bands;
    CutRule rule = CutRule::Start; // the rule that ended the page above it
    bool folded = false; // the page rule folded a small drawing into this one
};

// A cut the aspect limit wanted and did not take, with the file page and row it
// would have ended at. It is the record of where the rule refused to cut, which is
// as useful for the data as the cuts themselves.
struct Rejection {
    int page = 0; // 1-based
    int row = 0;
    int wantedPage = 0; // 1-based
    int wantedRow = 0;
    CutReject reason = CutReject::NoGap;
};

struct Document {
    Comic comic;
    QString generatorVersion;
    QDateTime savedAt;
    int analysisVersion = 0;
    int contentVersion = 0;
    int slicingVersion = 0;
    Settings settings;
    bool decided = false;
    bool webtoon = false;
    bool complete = false;
    // One entry per page of the file, in stored pixels. An entry with no size is a
    // page the measurement never reached.
    QVector<QSize> pages;
    QVector<Cut> cuts;
    QVector<Rejection> rejected;
    // The reader's answer on a seam, and the measurement's own answer on the same
    // seam. They are two members so a corpus can tell a confirmation from a
    // correction. `machineSeams` is top-level rather than a `marks` key: an older
    // build writes unknown top-level members back, but drops an unknown key
    // inside `marks` (I22).
    QVector<SeamMark> seams;
    QVector<SeamMark> machineSeams;
    QVector<QPoint> forcedSplits;
    QVector<QPoint> manualJoins;
    QVector<TransformMark> rotations;
    // The reader's own cut layer, stored by its own version and applied after the
    // automatic table. It is a top-level member of the file, not a `marks` one:
    // an older build writes unknown top-level members back, while it would drop
    // an unknown key inside `marks`.
    UserMarks userMarks;
    // Retired, always empty in a file this build writes: it used to hold the pages
    // the reader jumped to, which started a run of their own. Still read, so a file
    // written by an older build opens; the pages of such a book are cut again from
    // its seams.
    QVector<int> cutAnchors;
    QVector<BackgroundColor> background;
    QVector<BackgroundCandidate> backgroundCandidates;
    // The content blob (`encodeContent`), base64 in the JSON, empty when it was not
    // embedded. It is what saves the reader a full pass over the archive; it is not
    // a label, the labels are the cuts above.
    QByteArray measurement;
    // Members this build does not know, kept as they were read and written back, so
    // a file written by a newer build survives being opened here.
    QJsonObject extra;
};

// `<comicPath>.ywc.json`, or `<parent>/<folder name>.ywc.json` for a folder
// comic: never inside the folder itself, where the page count and the cache key
// count the files. The comic does not have to exist.
QString pathFor(const QString &comicPath);

// The identity of the comic at `comicPath`: the value the library stores as
// `comic_info.hash`, SHA-1 of the first 512 KB of the file followed by its size,
// so a book has one identity in both places. A folder comic has no first bytes:
// its identity is the SHA-1 of the names and sizes of the files it holds, sorted by
// name, so a page added or removed makes the cut data stale instead of silently
// describing another book.
QString identityFor(const QString &comicPath);

// The comic at `comicPath` as the file describes it: base name, size (the total of
// the files for a folder comic), identity.
Comic describe(const QString &comicPath);

// The words the file and the cut table use for a rule. Fixed English words, not
// translated: the file is read by scripts, and a value that changes with the
// interface language cannot be filtered.
QString ruleName(CutRule rule);
bool ruleFromName(const QString &name, CutRule *rule);
QString rejectName(CutReject reason);
bool rejectFromName(const QString &name, CutReject *reason);

// A document filled from the state of a book that has just been measured and from
// the cuts that state produced. The measurement is embedded only when asked for,
// and only for a completely measured book: half a measurement is worth nothing to
// the next reader and costs the size of the whole blob.
Document documentFrom(const State &state, const QString &comicPath, const Settings &settings,
                      const QVector<Cut> &cuts, const QVector<Rejection> &rejected, bool withMeasurement);

// The state the reader works with, from the file. A book whose measurement was not
// embedded comes back with its page sizes and its marks, and with no content
// measurement: the reader shows the stored cuts and measures a page again when it
// needs one.
State stateFrom(const Document &document);

// The text of the file. Key order is fixed and every list member sits on one line,
// so two versions of one book diff cleanly; a parser sees plain JSON.
QByteArray toJson(const Document &document);
bool fromJson(const QByteArray &json, Document *document, QString *error = nullptr);

// Writes the file next to the comic, atomically: a full temporary file in the same
// folder, then a rename. A failed write leaves the previous file (or no file) and
// never half a document.
bool write(const QString &comicPath, const Document &document, QString *error = nullptr);

enum class Status {
    Missing, // there is no file next to the comic
    Unreadable, // there is one, but this build cannot use it: damaged, or from a newer build
    Stale, // it describes another comic: the file was replaced, or its identity moved
    Valid
};
// Reads the file next to the comic and checks that it still describes it. `error`
// says why an `Unreadable` file was refused; it is an internal message, not text
// for the reader.
Status read(const QString &comicPath, Document *document, QString *error = nullptr);

} // namespace Sidecar
} // namespace Webtoon

#endif // WEBTOON_SIDECAR_H
