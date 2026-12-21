#ifndef WEBTOON_BACKGROUND_H
#define WEBTOON_BACKGROUND_H

#include "webtoon_slicer.h"

#include <QVector>

namespace Webtoon {

// A run of stored rows that carries no artwork: the colour is the same from the
// left edge to the right edge (after the page border is cropped away) and the
// rows above and below it are nearly the same colour too. It is measured from
// the edges of the page, not from a palette: a black break on white paper and a
// white gutter on black paper are both empty. Stored coordinates, `bottom`
// exclusive.
struct EmptyBand {
    int top = 0;
    int bottom = 0;
    quint8 red = 255;
    quint8 green = 255;
    quint8 blue = 255;
    // How much the row mean changes from one end of the band to the other, in
    // grey levels. A scan's paper drifts a few levels; a gradient is a drawing.
    // The measurement records it instead of rejecting the band, so the reader can
    // change the tolerance without measuring the book again.
    int drift = 0;
    // A coarse brightness profile: one byte per `kQuietBandRows` stored rows of
    // the band, the mean row grey of that slice. `drift` says how far the band
    // moves; this says where. A band may end in a gradient while its other end
    // is a flat break, and `gapsOf` cuts at that flat end instead of throwing
    // the whole band away. Empty for a band measured before the profile existed.
    QVector<quint8> profile;
    // The larger share of the two neutral tones the band is made of, in percent:
    // paper white and ink black, where the three channels agree. A band that
    // drifts in brightness while staying paper or ink (a scan's white fog, a
    // soft black edge) still reads as blank here, which is what the size of the
    // band alone cannot tell. A picture split evenly between black and white is
    // not neutral in this sense: the *larger* tone is what counts.
    quint8 neutral = 0;
    // How much of the band is one colour, in percent: the share of its pixels
    // within the row tolerance of their own row mean. A band that reaches
    // `kUniformBandShare` is a blank the reader may drop. A band below it has no
    // edges either, so a page may still end in it, but it carries something
    // drawn (paper texture, the slow gradient of a scan), so its rows are never
    // dropped: cutting there is free, throwing it away is not.
    quint8 uniform = 100;
    // The column signature (see `PageArtwork::structure`) of the bands just above
    // and just below this blank, `kStructureBins` bytes each: empty when the blank
    // reaches the edge of the page. The signature of the blank itself says little
    // (its rows carry no edges by definition); the question a rule asks is whether
    // the drawings on its two sides continue each other, and that is the bands
    // touching it. Stored, not read yet.
    QVector<quint8> aboveStructure;
    QVector<quint8> belowStructure;

    int height() const { return bottom - top; }
};

// One colour of empty band, as the reader sees it in the background window. A
// scan does not give one colour code, so a colour is a range, not a value.
struct BackgroundColor {
    int red = 255;
    int green = 255;
    int blue = 255;
    // Largest per-channel distance still accepted as the same colour.
    int tolerance = 12;

    bool matches(int r, int g, int b) const
    {
        return qAbs(r - red) <= tolerance && qAbs(g - green) <= tolerance && qAbs(b - blue) <= tolerance;
    }
};

// One colour the empty bands of a book use, with the pages it was found on.
// `examples` holds 1-based source pages, the strongest first.
struct BackgroundCandidate {
    BackgroundColor color;
    int pages = 0;
    int bands = 0;
    QVector<int> examples;

    int score() const { return pages * 1000 + bands; }
};

// A run shorter than this (stored pixels) is a speck of noise or a gutter
// between two lines of a speech balloon, not a band between two drawings.
constexpr int kMinBackgroundRows = 8;

// A band is only compressed away when it is at least this many stored rows, and
// at least this share of the page. A short flat run is the fill of a panel: it
// may still be a cut point, but it is not thrown away.
constexpr int kMinCompressRows = 200;
constexpr qreal kMinCompressShare = 0.05;

// The shortest band the reader may compress away on a page of `storedHeight`.
int compressionFloor(int storedHeight);

// The share of one neutral tone (paper white or ink black) at which a band that
// drifts too much to pass `maxDrift` still counts as empty. A scan's white fog
// and the soft black edge of an export are one tone throughout; a picture split
// between black and white is not, because only the larger tone is counted.
constexpr int kEmptyNeutralShare = 85;

// The share of one colour at which a band that has no edges is also flat enough
// to be dropped from a page. KCC calls a strip with no edge at all a boundary,
// and it is one: a page may end there. Whether the rows may also be compressed
// away is a different question, and one that paper texture, a scan's noise and a
// slow gradient all answer with "no".
constexpr int kUniformBandShare = 90;

// How far a pixel may sit from the page's own tone, per channel, and still be
// that tone, in grey levels. The tone is the coarse colour most of the page is
// made of: the white of an ordinary page, the black of a night scene or a
// letterbox, the blue of a coloured page. A scan's paper moves a few levels; the
// shading of a drawing moves more, which is what keeps the share below 100.
constexpr int kToneTolerance = 12;

// The gaps of one page for the slicer. A band is a gap whatever its colour, so
// the page rule can end a drawing at it; `compressible` says whether the blank
// rows may be dropped. A band whose colour the reader excluded is kept: it is
// still a cut point, but the rows stay on the page. A band that drifts in
// brightness by more than `maxDrift` grey levels is a gradient, not a blank, and
// is not a gap as a whole; a flat head or tail of it (a break that fades into
// the drawing below) is still a gap, so the drawings around the gradient are
// kept apart. A band with no profile has no such flat end to find.
//
// A drifting band that is still mostly one neutral tone is the exception: the
// white fog of a scan and a soft black edge drift too much to pass `maxDrift`
// yet carry no artwork, so a band whose `neutral` reaches
// `kEmptyNeutralShare` is a gap as a whole.
//
// A band below `kUniformBandShare` is a *soft* gap: it has no edges, so nothing
// is cut through, but it is not one colour either, so it is paper texture, a
// scan's noise or a slow gradient rather than the blank an export leaves. A page
// may end in it, and it never ends a drawing and its rows are never dropped.
QVector<Gap> gapsOf(const QVector<EmptyBand> &bands, int storedHeight,
                    const QVector<BackgroundColor> &keep, int maxDrift);

// The drift a long-page audit still accepts. The reader's tolerance is a setting
// (2 is strict), and at that value a scanned gutter whose paper texture moves by
// three grey levels is a gradient: it is dropped, and the page it should have
// ended stays as tall as it is. The audit reads those bands again with this
// budget instead. It is not the reader's setting because a cut taken here is only
// a last resort on a page that is already several screens tall.
constexpr int kAuditDrift = 16;

// The gaps a page taller than the limit may still be cut at: the edge-free bands
// the reader's `gapsOf` threw away as gradients, kept when they are paper or ink.
// A coloured sky drifts as well and is not paper, which is what keeps the audit
// from cutting through a drawing. These gaps end a page; their rows are never
// dropped, because a band that drifts may be part of the picture.
QVector<Gap> longPageGapsOf(const QVector<EmptyBand> &bands, int storedHeight,
                            const QVector<BackgroundColor> &keep);

// The share of a band that has to be the paper of its page for the band to be one
// of a paper gutter, in percent. The bands are `kQuietBandRows` rows each.
constexpr int kPaperShare = 95;

// The share of a band that has to be one light neutral fill, and the grey that
// fill has to reach, for a band that is not the paper of the page to count as
// blank anyway. The paper of a page is one tone; the off-white of an export, the
// fill of a large balloon and the flat white inside a drawing are others, and a
// gutter between two pictures may be made of any of them. A tinted fill never
// counts, which is what keeps a sky from reading as blank (the measurement
// stores 0 for a band whose dominant colour is tinted).
constexpr int kFillShare = 90;
constexpr int kFillGrey = 200;

// The same, for a background that is black rather than white: a webtoon drawn on
// black paper has its gutters made of the dark tone instead. The fill profile
// stores the grey of the band's neutral dominant colour, so a dark fill is a low
// value; a band whose colour is tinted is not stored at all and reads as 0, which
// is why the neutral share is asked for as well: a black gutter is ink, a dark
// colour of the artwork is not.
constexpr int kInkFillGrey = 40;
constexpr int kInkFillNeutral = 85;

// The shortest run of blank bands that is a gutter between two pictures. Three
// bands: a narrower white between two pictures is usually the margin of a
// balloon, not a cut a reader would make, and every cut costs a page turn.
constexpr int kPaperMinRows = 3 * kQuietBandRows;

// The paper gutters of one page: runs of bands that are nothing but paper (or
// one neutral fill of their own, light or dark), at least `minRows` stored rows
// long. This is not the empty-band measurement: a balloon sitting in the gutter
// is not paper, but its frame, fill and tail are, so the gutter around its text
// still reads as paper; the text itself does not, which is why a cut taken here
// never crosses a line of dialogue. `paper`, `fill`, `dominant` and `neutral`
// are the per-band profiles of the page (see `PageArtwork`). The gaps end a page
// and never drop their rows: a balloon may be sitting in them.
QVector<Gap> paperGapsOf(const QVector<quint8> &paper, const QVector<quint8> &fill,
                         const QVector<quint8> &dominant, const QVector<quint8> &neutral, int storedHeight,
                         int minRows = kPaperMinRows);

// Every colour the empty bands of a book use, strongest first. Pages whose
// content could not be measured are simply absent from `pages`. Bands that drift
// by more than `maxDrift` are gradients, not blanks, and are left out.
QVector<BackgroundCandidate> collectBackgroundCandidates(const QVector<QVector<EmptyBand>> &pages,
                                                         int maxDrift, int maxExamples = 6);

// Whether one of `keep` matches the colour of `band`.
bool bandIsKept(const EmptyBand &band, const QVector<BackgroundColor> &keep);

} // namespace Webtoon

#endif // WEBTOON_BACKGROUND_H
