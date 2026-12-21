#ifndef WEBTOON_SLICER_H
#define WEBTOON_SLICER_H

#include <QPoint>
#include <QSize>
#include <QVector>

namespace Webtoon {

// One speech balloon, a burst or a caption bar, as the rows it covers in the
// stored coordinates of its page. `top`/`bottom` are the letters themselves and
// the guard around them: a cut must never cross this box. The detector may miss
// a balloon; a region that is found is never cut.
//
// `frameTop`/`frameBottom` are the fill the letters sit on, grown out to the
// outline that closes it (the frame a reader sees). An empty frame (top ==
// bottom) means the fill was not closed: a caption written straight on the
// page's paper, or a balloon whose outline the analysis did not resolve. The
// frame is not a hard guard; it is what lets a page end just outside a balloon
// instead of through its outline, and a cut is placed outside it whenever the
// page has to end near it.
//
// `fill` is the colour of that fill as `qRgb`, sampled in the ring around the
// letters rather than inside them: the white of a balloon, the yellow of a
// caption bar, the black a sound effect is drawn on. 0 means the detector did
// not establish one. It is the fill the *letters* sit on, which is what lets a
// rule tell a balloon's white from the page's paper instead of cutting the
// inside of a balloon.
//
// `frameLeft`/`frameRight` are the columns of that fill in stored coordinates, a
// pair with `frameTop`/`frameBottom`: 0 when there is no frame. A rule that has
// to decide whether the ink on a row is the balloon's own outline or a stroke
// through its white needs to know which columns the balloon covers.
//
// `tailDirection` is the side of the fill that narrows into the balloon's tail,
// and `tailX`/`tailY` are the tip of that tail in stored coordinates. A tail is
// where the fill comes to a point: it says which way the speaker is, so a rule
// can keep a balloon with the drawing it belongs to. `Unknown` means the
// measurement did not establish one, which is not "no tail": a round balloon, a
// caption bar and a balloon whose fill was not measured all read that way, and a
// rule must leave them as they are rather than guess.
enum class TailDirection : quint8 {
    Unknown = 0,
    Up = 1,
    Down = 2,
    Left = 3,
    Right = 4
};

struct TextRegion {
    int top = 0;
    int bottom = 0; // exclusive
    int frameTop = 0;
    int frameBottom = 0; // exclusive
    quint32 fill = 0;
    int frameLeft = 0;
    int frameRight = 0; // exclusive
    int tailX = 0;
    int tailY = 0;
    TailDirection tailDirection = TailDirection::Unknown;

    int height() const { return bottom - top; }
    bool hasFrame() const { return frameBottom > frameTop; }
    bool hasTail() const { return tailDirection != TailDirection::Unknown; }
};

// What the measurement knows about the drawings of a page besides its blank
// bands and colour profiles. `balloons` are the regions a cut must not cross.
// `structure` is the signature per `kQuietBandRows` rows, `kStructureBins` bytes
// each: the mean horizontal edge energy of a vertical slice of the page. Two
// neighbouring signatures that agree say the same drawing continues across the
// row between them, and one that changes across the whole width says two pictures
// meet there. Edges rather than mean grey, because two pictures of one scene share
// their tones while their outlines differ, and one drawing keeps its outlines
// however it shades. `paper` is the share of each band (percent) whose pixels are
// the paper of this page: a gutter between two pictures even when a balloon sits
// in it. `fill` is the grey of each band's dominant colour when that colour is
// one neutral tone (0 when it is tinted or the band has no dominant colour): the
// tone a band is made of when it is not the page's paper, such as the off-white of
// an export or the fill of a large balloon. All are in stored coordinates, in the
// same band grid as the other profiles.
constexpr int kStructureBins = 16;

struct PageArtwork {
    QVector<TextRegion> balloons;
    // One entry per line of type the detector read, in stored rows, with no frame:
    // the box of the letters only. `balloons` merges the lines that share a
    // balloon, which is what a cut needs; these keep the count, so a rule can ask
    // how many blocks of type one frame holds. A line that was merged into a
    // balloon still appears here once.
    QVector<TextRegion> textLines;
    QVector<quint8> structure;
    QVector<quint8> paper;
    QVector<quint8> fill;
    // The share of each band taken by its dominant colour, in percent: the same
    // profile the run merges for the dialogue tests, kept per page so a gutter
    // can ask whether a light fill really covers the band.
    QVector<quint8> dominant;
    // The share of each band made of paper or ink, in percent. A dark gutter is
    // one neutral tone whose grey the `fill` profile cannot tell from "no
    // dominant colour" (both are stored as 0), so the neutral share is what
    // says the band is black paper rather than a dark colour of the artwork.
    QVector<quint8> neutral;
    // The page's own tone as `qRgb` (0 when the page has none), and the share of
    // each band within `kToneTolerance` of it, in percent. Unlike `paper`, this is
    // the colour the page is made of rather than its brightest one: a black floor,
    // a coloured wall and a white margin are each the tone of their own page.
    quint32 tone = 0;
    QVector<quint8> toneShare;
    // How much ink lies *inside* the fill of a balloon on each analysis row: the
    // strong steps strictly within a frame's interior columns, counted, 0 where
    // the row crosses no frame. The row ink cannot answer this (a balloon's own
    // outline and a stroke across its white carry the same count); this can, so a
    // rule can tell the shared padding between two blocks of one frame from a
    // drawing that runs through it. Same row grid as `PageMeasurement::ink`, which
    // is not carried here.
    QVector<quint8> frameInk;
    // Which sixteenths of each analysis row carry a strong step, as the
    // measurement stores them (`State::inkBins`). The row ink says whether a row
    // has ink, not where: a row through a balloon's white carries its outline on
    // both sides, exactly two narrow groups, while a stroke across it is one wide
    // group or several. Empty for a caller that does not hand it in.
    QVector<quint16> inkBins;
};

// One virtual page: a horizontal band of a source page, in the stored pixel
// coordinates of that page (the ones QImageReader::size() reports, before any
// rotation).
struct Slice {
    int sourcePage = 0;
    int top = 0;
    int bottom = 0; // exclusive

    int height() const { return bottom - top; }

    bool operator==(const Slice &other) const
    {
        return sourcePage == other.sourcePage && top == other.top && bottom == other.bottom;
    }
    bool operator!=(const Slice &other) const { return !(*this == other); }
};

// One virtual page of the book, as the bands it is made of in reading order. A
// page that shows one drawing of one file page has one band; a page that joins
// the end of one file page with the beginning of the next has two, the bottom
// of the first page above the top of the next one. A run of blank rows is
// simply left out of every band: the reader never gets a page of empty paper.
struct BandedSlice {
    QVector<Slice> bands;

    int firstPage() const { return bands.isEmpty() ? -1 : bands.first().sourcePage; }
    int height() const
    {
        int total = 0;
        for (const Slice &band : bands) {
            total += band.height();
        }
        return total;
    }
};

// The rule that ended the page above a virtual page, so a cut the reader did not
// expect can be explained. Nothing in the slicing depends on it: it is only
// reported to a caller that asks for the origins (see `sliceRun`).
enum class CutRule {
    Start = 0, // the beginning of the run
    Gap, // an empty band between two drawings
    Height, // a page cut where no boundary of its own was measured (retired, kept for old caches)
    Seam, // a file seam the drawings do not continue across
    Manual, // a row the reader marked "cut here"
    Dialogue, // a dialogue frame used as a separator inside a tall block (retired)
    Balloon, // the outer edge of a balloon or a caption bar (retired)
    Aspect, // the page aspect limit, at a boundary inside the page
    HardBlank, // a blank too thin, or too close to the edge, to have been measured (retired)
    Grid, // the uniform grid, while the page has not been measured
    GapAudit, // a cut a second, more careful measurement of a long page found
    Gutter, // the paper or ink between two pictures of a page too tall for one, a balloon may sit in it
    Step // a full-width edge between two pictures, where no blank was measured
};

// Why a virtual page is where it is: the rule that made the boundary above it,
// and whether the page rule folded more than one drawing into it (a small drawing,
// a speck or a dialogue frame). The bands of the page say the rest.
struct SliceOrigin {
    CutRule rule = CutRule::Start;
    bool folded = false;
    // The rows of the cut this page was made from, in strip coordinates. Only
    // diagnostics reads them: the offline gate asks where a boundary actually
    // sits (on ink? inside a measured blank?) and not only which rule made it.
    int top = 0;
    int bottom = 0;
};

// Why the page aspect limit left a page as tall as it is. A page that ends up far
// taller than the limit has one of these per piece that could not be cut, which
// is what tells "no empty band at all" from "an empty band that would separate a
// frame the fold already placed".
enum class CutReject {
    Fold = 0, // the cut would separate a dialogue frame from its picture
    Dialogue, // both sides of the band read as dialogue, so neither is a picture
    Thin, // a side of the band carries less than the smallest drawing
    Text, // the cut would cross a balloon or a caption bar
    Artwork, // the drawing continues across every row the limit would allow
    NoGap // no empty band inside the page at all
};

struct RejectedCut {
    // Strip row the page would have ended at, or the middle of the band it could
    // not use, measured from the top of the first page of the run.
    int row = 0;
    int wanted = 0; // strip row the aspect limit aimed at
    CutReject reason = CutReject::NoGap;
};

// A run of rows that carries no drawing: white paper, a flat colour fill, a
// black scene break. Stored coordinates of one page, `bottom` exclusive.
//
// Every gap is a place where a page may end, because there is nothing to cut
// through. `compressible` says whether the blank rows may also be dropped: a
// band that is too short to be a break between drawings, or whose colour the
// reader excluded, stays on the page and is cut through its middle instead.
struct Gap {
    int top = 0;
    int bottom = 0;
    bool compressible = true;
    // The colour of the band is one the reader asked to keep: the rows stay on
    // the page whatever their height, and a gap that spans a seam stays kept when
    // either half is.
    bool kept = false;
    // Measured as no edges at all but not as one colour: paper texture, a scan's
    // noise, a slow gradient. It does not end a drawing and its rows are never
    // dropped. A flat sky inside one drawing looks like this from the edges
    // alone, so the page rule never sees a soft gap.
    bool soft = false;
    // The drawing continues across this band: the same figure on the same floor,
    // the white of a card the picture is drawn on. It is not a boundary between
    // two pictures, so no page ends here, but the rows are still blank and still
    // compressed. A band is only marked when the edge signature above and below
    // it agrees; the page rule leaves the question open otherwise.
    bool insideDrawing = false;
    // Whether the band is one tone of its page, paper or ink: the raw material of
    // "blank". It is measured from the colour profiles of its bands, not from the
    // one-colour test of the empty-band measurement, so paper texture, a scan's
    // noise and the off-white of an export still count: the rows are blank, they
    // are just not perfectly flat. `oneTone` is what a page may be cut in and
    // what may be dropped from it.
    bool oneTone = false;
    // The band carries edges across it (a frame drawn on it, a balloon outline, a
    // caption bar): it is one tone, so it may still end a page between two
    // pictures, but its rows are never dropped. A cut here is the paper gutter
    // that a balloon sits in, not a break in the artwork.
    bool edges = false;

    int height() const { return bottom - top; }
};

// Resolution of the quietness profile measured for every page: one byte per
// `kQuietBandRows` rows, the smallest amount of ink found in that band. 0 is a
// blank strip. The profile is what lets a page that is too tall still be cut
// between two drawings instead of through one.
constexpr int kQuietBandRows = 16;

// What happens to the blank band between two drawings.
enum class GapMode {
    // The blank rows are dropped from the page: only a small margin stays
    // around each drawing. A joined drawing reads as one picture; the strip of
    // white an export leaves between the files does not push it apart. This is
    // the default, because a webtoon already carries a lot of white of its own.
    Compress = 0,
    // The blank rows stay and the page boundary falls in the middle of the
    // band, so each page keeps one half of it.
    Keep = 1
};

// How much blank a compressed band keeps on each side of a drawing.
enum class GapMarginMode {
    // A fixed number of stored pixels. The default: a webtoon is drawn edge to
    // edge, so the reader wants a hairline of paper, not a share of the page.
    Fixed = 0,
    // A share of the page width, the rule the margin had before it was a
    // setting. On a 800 pixel page, 2 percent is the 22 pixels of old.
    Percent = 1
};

// How "webtoon to pages" turns the drawings of a book into pages. The drawing is
// the unit: a blank band or a seam that does not join ends a page, never the
// height of the screen. The height of a page is therefore not constant.
struct SliceSettings {
    // A drawing flatter than this (its own height / width, without the empty
    // bands around it) is not shown on its own: a thin strip of a panel edge, a
    // lone speech balloon, or a row of stray pixels is folded into the page
    // before or after it instead of becoming a page of its own. Measured on the
    // drawing, so the margin the compression leaves around it does not push it
    // over the threshold. The test is strictly "flatter than": a drawing exactly
    // at the threshold still gets its own page, which is what "smallest drawing"
    // says. Half the width is the default: on a 800 pixel page a drawing needs
    // 400 rows of its own to stand alone.
    qreal minPanelAspect = 0.5;
    // Two pages only join when their widths are this close; a step at the seam
    // would show as a jump in the artwork.
    qreal widthTolerance = 0.02;
    // What happens to the blank band between two drawings: compressed to a
    // margin, or kept and cut through its middle. Compressed is the default.
    GapMode gapMode = GapMode::Compress;
    // How much blank a compressed band keeps on each side of a drawing, and in
    // which unit. `gapMarginPixels` is stored pixels, `gapMarginPercent` a share
    // of the page width. The margin is only ever kept around artwork: the rest
    // of a compressed band is dropped.
    GapMarginMode gapMarginMode = GapMarginMode::Fixed;
    int gapMarginPixels = 5;
    qreal gapMarginPercent = 2.0;
    // The tallest a page may be, as a multiple of its width, even when nothing
    // else limits it. A page taller than this is cut at an empty band inside it,
    // so a comic exported as very long pages still reads in screen-sized steps
    // instead of one page per export. A page with no boundary at all and no
    // cut the evidence supports is left as tall as it is: cutting a figure in
    // half costs more than reading one long page. Zero turns the rule off.
    qreal maxPageAspect = 2.0;
    // How far past the aspect limit a fold may go: a page a quarter taller than
    // the limit reads better than a page turn for one balloon, and the fold already
    // decided the frame belongs to the picture beside it. Zero keeps the limit
    // absolute. The value is a share of the limit, 0.25 is a quarter.
    qreal dialogueOvershoot = 0.25;
};

// Height of one slice of the uniform fallback, used while a page has not been
// measured yet. The setting it used to come from is retired; see
// `Configuration::getWebtoonAspect`.
constexpr qreal kFallbackAspect = 1.4;

int sliceHeightForWidth(int width, qreal aspect);

// The uniform fallback, used while a page has not been measured yet: a page
// that is at most 1.5 slices tall stays whole, up to two slices share the strip
// the rule would otherwise lose, and longer pages are cut on a regular grid.
// It never cuts through a drawing on purpose; `sliceRun` below is the rule that
// does.
QVector<Slice> slicePage(const QSize &pageSize, qreal aspect);

// The pages of a run made by file pages [first..last], read as one strip.
//
// This is the rule of "webtoon to pages", and it works on drawings, not on a
// grid:
//
//  - a run of blank or flat rows (a `Gap`) ends a drawing, so it is where a page
//    ends; the cut lands in the middle of the band, so nothing is lost;
//  - a drawing that continues from the bottom of one file page into the top of
//    the next one is one page, however the files were cut. The seam decides:
//    `seams[pair] == 1` joins, `0` forces a page boundary, `2` (one side blank)
//    is a boundary too, `-1` (not measured yet) keeps the drawings apart for now;
//  - two file pages of different widths never join;
//  - a page is never cut inside one drawing. A drawing much taller than it is
//    wide is still read in steps when it carries a measured empty band or a
//    full-width edge of its own; a page of one continuous drawing with neither
//    stays as tall as the drawing is, however tall that is. Cutting a figure in
//    half costs more than reading one long page, which is why nothing in this
//    rule sets a page height of its own;
//  - a drawing whose own height (not the height of the page around it) is
//    flatter than `settings.minPanelAspect` is folded into a neighbour rather
//    than becoming a page of its own, and so is a drawing much smaller than both
//    drawings beside it (two and a half times smaller): a line of dialogue
//    between two big panels is read with them instead of taking a page turn.
//
//    A drawing drawn as dialogue is a dialogue frame: a balloon, a caption bar or
//    a burst is a fill with a few glyphs on it, so its rows carry almost no
//    texture and its pixels are paper and ink, while a drawing is textured even
//    where it is calm. A frame exactly at the smallest drawing still folds, a
//    frame is never the picture a small drawing folds into, and a frame of any
//    height folds into the nearest picture on either side, so a balloon that ends
//    a page is read with the picture above or below it instead of taking a page
//    turn. A frame may push its page up to `settings.dialogueOvershoot` past the
//    aspect limit: a line of dialogue at the bottom of a picture belongs to it.
//    Ties go to the smaller picture, then to the later page. A run that carries
//    no picture at all is a title page or a chapter break, and its frames keep
//    their pages.
//
//    The nearest picture (a drawing at or above the smallest one that is not
//    dialogue) wins, skipping the specks and dialogue frames in between, at most
//    two parts away. The blank between
//    two drawings is still compressed or kept as the reader asked, never
//    re-glued into the page. The height a page is judged by is the sum of its
//    drawings that are panels: one smaller than half of `minPanelAspect` is a
//    speck (a music note, a stray line) and does not count, so two specks cannot
//    add up to a page of their own;
//  - a page that is much taller than it is wide is read in steps even when the
//    file, the seams and the page rule all left it whole: an export of one long
//    image per page would otherwise be one page per chapter. The cut lands in an
//    empty band inside it, and only where both sides keep a page's worth of
//    artwork. A side that is nothing but dialogue or bare paper is not a page of
//    its own: the page rule that follows folds it into the picture beside it, so
//    a balloon that was folded into its picture stays with it and a long page of
//    several drawings is read in screen-sized steps;
//  - when no empty band is measured inside such a page, a *step* between two
//    pictures may still end it (`Step`): the edge signature of one band changes
//    across the whole width at once, which is a border line or the seam between
//    two panels, and the band is not one the drawing continues across. A line that
//    covers half the width is part of a drawing and not a step;
//  - a page that is still too tall after that gets a second measurement of the
//    same bands, with a wider drift tolerance and only paper or ink accepted, so a
//    scanned gutter that paper texture had hidden is found (`GapAudit`). The old
//    hard cut is only a hint here: a run of rows with almost no ink, short enough
//    to be the white an export leaves, textured on both sides and made of paper or
//    ink. All four have to hold, because a bright sky or a colour boundary inside
//    one drawing looks like the first two on their own; otherwise the page is left
//    as tall as it is and a rejection says why;
//  - a page that is still too tall and has no empty band may end in a *paper
//    gutter*: two or more bands of nothing but the paper of the page, with a
//    picture on each side (`Gutter`). A balloon sitting in the gutter does not hide
//    it, because only the paper is measured: the picture is what decides, the
//    balloon's frame, fill and tail may be cut, and its text may not. A joined file
//    seam is never a cut of its own: restoring it would cut through the drawing the
//    seam rule stitched together;
//  - a page that is much taller than it is wide (at least twice the width) may
//    also be separated by a dialogue frame inside one drawing: a caption bar or
//    a burst that touches the pictures above and below it, so no empty band is
//    measured between them. The frame stays whole and on the side whose picture
//    is smaller (the distance is not consulted; a tie keeps it on the lower
//    page), and one frame separates a block at most;
//  - `forcedSplits` are rows the reader marked as "cut here", as (page, row);
//    they are hard page boundaries, which is the manual escape hatch for a very
//    tall drawing that the reader would rather read in two steps.
//
// `artwork` is the part of the measurement that knows where the dialogue is and
// whether a drawing continues across a row (see `PageArtwork`); an empty entry
// keeps the rules that only look at the profiles. With it:
//
//  - no cut is ever placed inside a balloon, a burst or a caption bar, whatever
//    rule asks for it: a page would otherwise start or end with half a line of
//    dialogue. A blank band that lives inside one (the white between two lines of
//    text) is not a break between drawings, so it does not end the block either;
//  - a row whose two neighbouring bands carry the same edge layout is a row the
//    drawing continues across, so a blank band there is the inside of one picture
//    and does not end a page: the picture wins when the evidence is ambiguous.
//    The blank rows are still compressed away, so the page does not carry them.
//
// `startRow` lets the reader cut a run a piece at a time: it is a row of the
// strip measured from the top of page `first`, and it is where the new pages
// begin. Rows above it are read as a page boundary the reader has already seen,
// so the result starts there and never reaches back. Zero cuts the whole range.
// The reader uses it to keep the pages it has already shown and only cut the
// pages the measurement has just reached, which is what keeps a long run from
// being cut again from the top on every measured page.
//
// `pageGaps[page]`, `pageQuiet[page]`, `pageDominant[page]`,
// `pageDominantPair[page]` and `pageNeutral[page]` are the measurement of that
// page; an empty `pageQuiet` means the page has not been measured, and the run
// falls back to the uniform rule. `pageDominant` is the share of one flat
// colour, `pageDominantPair` the share of the two largest colours: a speech
// balloon is one fill, a burst drawn as black speed lines around a white balloon
// is two tones, and a shaded drawing is neither. `pageNeutral` is the share of
// paper and ink together, which is what a burst drawn over a white balloon
// leaves; it also tells a frame from a picture when neither of the other two
// profiles is conclusive.
//
// `origins`, when given, receives why each returned page is where it is, and
// `rejections` the cuts the page aspect limit wanted and did not take. Both are
// diagnostics, one entry per returned page and one per failed split; passing
// nullptr (the default) costs nothing.
//
// `auditGaps` is the second, more careful measurement of each page: the empty
// bands the reader's drift setting rejected as gradients. A page that would be
// left longer than the aspect limit is searched again in these, so a scanned
// gutter with paper texture still ends a page while a coloured sky does not.
//
// `pageInk` is the measurement's per-row ink (see `State::ink`): for every page,
// one byte per analysis row, and `pageInkScale` the number of stored rows one
// analysis row covers. A page whose entry is empty - an old measurement, or a
// caller that has none - falls back to the band profile, so the rules read the
// same on both.
QVector<BandedSlice> sliceRun(const QVector<QSize> &pageSizes,
                              const QVector<QVector<Gap>> &pageGaps,
                              const QVector<QVector<quint8>> &pageQuiet,
                              const QVector<QVector<quint8>> &pageDominant,
                              const QVector<QVector<quint8>> &pageDominantPair,
                              const QVector<QVector<quint8>> &pageNeutral,
                              const QVector<int> &seams,
                              const QVector<QPoint> &forcedSplits,
                              int first, int last,
                              const SliceSettings &settings,
                              QVector<SliceOrigin> *origins = nullptr,
                              QVector<RejectedCut> *rejections = nullptr,
                              const QVector<PageArtwork> &artwork = QVector<PageArtwork>(),
                              const QVector<QVector<Gap>> &auditGaps = QVector<QVector<Gap>>(),
                              const QVector<QVector<quint8>> &pageInk = QVector<QVector<quint8>>(),
                              const QVector<qreal> &pageInkScale = QVector<qreal>());
QVector<BandedSlice> sliceRun(const QVector<QSize> &pageSizes,
                              const QVector<QVector<Gap>> &pageGaps,
                              const QVector<QVector<quint8>> &pageQuiet,
                              const QVector<QVector<quint8>> &pageDominant,
                              const QVector<QVector<quint8>> &pageDominantPair,
                              const QVector<QVector<quint8>> &pageNeutral,
                              const QVector<int> &seams,
                              const QVector<QPoint> &forcedSplits,
                              int first, int last, int startRow,
                              const SliceSettings &settings,
                              QVector<SliceOrigin> *origins = nullptr,
                              QVector<RejectedCut> *rejections = nullptr,
                              const QVector<PageArtwork> &artwork = QVector<PageArtwork>(),
                              const QVector<QVector<Gap>> &auditGaps = QVector<QVector<Gap>>(),
                              QVector<QPair<int, int>> *compressed = nullptr,
                              const QVector<QVector<quint8>> &pageInk = QVector<QVector<quint8>>(),
                              const QVector<qreal> &pageInkScale = QVector<qreal>());

// Slices of every page, in reading order, with `sourcePage` filled in.
QVector<Slice> slicePages(const QVector<QSize> &pageSizes, qreal aspect);

// Whether every measurement the cut of `page` reads is in, for a run of file
// pages [runStart..runLast] and the whole book's `seams` (one per adjacent pair).
//
// The cut of a page is a function of the pages above and below it, so publishing
// a page before they are measured publishes a guess: an unknown seam reads as a
// break, and two file pages that later turn out to continue each other were shown
// as two. A page is published only when its window is final:
//
//  - the page itself is measured;
//  - the page below is measured and the seam between them is known, unless the
//    run ends at `page`; at the end of a run the seam below still has to be known
//    (a run whose tail is only the edge of the measurement is not a boundary),
//    except at the end of the file, where there is nothing below;
//  - the seam above is known, and, inside the run, the page above is measured.
//    At the top of a run the page above belongs to the run that was already cut,
//    so it is not part of this window.
bool pageWindowReady(const QVector<int> &seams, const QVector<bool> &contentMeasured,
                     int runStart, int runLast, int page);

// Whether a line of letters that the file boundary cut in two straddles the seam
// between two pages: the page above ends on text and the page below begins on
// text, both within `margin` rows of the edge. Such a seam is not a page
// boundary, whatever the edge measurement says: a page edge there shaves the
// line, and the page above cannot keep any more of it because the file ends.
// `aboveHeight` and `belowHeight` are the two pages in stored rows.
bool textStraddlesSeam(const QVector<TextRegion> &above, int aboveHeight, const QVector<TextRegion> &below,
                       int belowHeight, int margin);

// The margin `textStraddlesSeam` uses: one band of rows, the guard a line of
// letters already carries.
constexpr int kSeamTextRows = kQuietBandRows;

// The seams whose answer changed from one *known* value into the other after the
// pages above them were published: `0`/`2` -> `1` (two files turn out to be one
// drawing) or `1` -> `0`/`2` (one drawing turns out to be two files). A seam that
// was not measured (`-1`) is not a change: nothing above it has been published,
// because a page waits for its window. These are the seams the re-cut switch
// applies to; a hand join and a seam that the text rule closes read the same way.
QVector<int> changedSeams(const QVector<int> &published, const QVector<int> &effective);

// The order in which the runs of a book are cut when only part of the table is
// wanted now: the run that holds `focusPage` first, then the runs nearest it,
// a tie going to the lower page. `runStarts` holds the first file page of every
// run, ascending; a run whose entry in `pending` is false is left out, because
// it is already cut. One run, one table: a reader opening a book needs the table
// of the run on screen before the first paint, and the rest afterwards.
QVector<int> cutOrder(const QVector<int> &runStarts, const QVector<bool> &pending, int focusPage);

// First virtual page of `sourcePage`, or -1 when that page has no slice.
int firstSliceOfPage(const QVector<Slice> &slices, int sourcePage);

// The banded slice that holds `row` of `sourcePage`: the band the row is inside,
// otherwise the next band below it, otherwise, when the row is at or past the
// page's end, the last band that shows it. -1 when no band shows the page.
//
// One rule serves a jump and an edit (W82): the band below a row with no band is
// what the view can show next, and it is also the continuation of a piece whose
// top was trimmed. A whole piece that is gone leaves the next one, and a row
// below every band leaves the last band above, never the page's first cut.
int sliceForRow(const QVector<BandedSlice> &slices, int sourcePage, int row);

} // namespace Webtoon

#endif // WEBTOON_SLICER_H
