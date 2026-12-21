#ifndef __CONFIGURATION_H
#define __CONFIGURATION_H

#include "resize_image.h"
#include "webtoon/webtoon_slicer.h"
#include "yacreader_global_gui.h"

#include <QByteArray>
#include <QColor>
#include <QDate>
#include <QObject>
#include <QPointF>
#include <QSettings>
#include <QSize>
#include <QString>

#define CONF_FILE_PATH "."
#define SLIDE_ASPECT_RATIO 1.585

using namespace YACReader;

namespace YACReader {

enum FitMode {
    ToWidth = 0x01,
    ToHeight = 0x02,
    FullRes = 0x03,
    FullPage = 0x04
};

enum MouseMode {
    Normal,
    LeftRightNavigation,
    HotAreas
};

enum EscapeKeyBehavior {
    EscapeQuits = 0,
    EscapeCancelsMode = 1
};

// webtoon: what leaving the manual cut with unsaved changes does when the reader
// asked not to be questioned again. Save is the default: a silent discard is the
// one answer a reader cannot undo.
enum WebtoonCutUnsavedAnswer {
    WebtoonCutSaves = 0,
    WebtoonCutDiscards = 1
};

class Configuration : public QObject
{
    Q_OBJECT

private:
    QSettings *settings;

    // webtoon: a stored FitMode for one of the displays, or fit page when the
    // value is not one (an old profile, a hand-edited file).
    int webtoonFitMode(const char *key)
    {
        const int fit = settings->value(QString::fromLatin1(key), int(FullPage)).toInt();
        if (fit != ToWidth && fit != ToHeight && fit != FullRes) {
            return int(FullPage);
        }
        return fit;
    }
    Configuration();

public:
    static Configuration &getConfiguration()
    {
        static Configuration configuration;
        return configuration;
    }
    QSettings *getSettings();
    void load(QSettings *settings);
    // Writes the set of cutting values that works for most books. The reader does
    // not have to tune anything; the values are here for a developer who has to
    // look at one book's cuts. `load` applies them once to a settings file written
    // by an older version, and the settings dialog applies them when asked.
    void applyWebtoonDefaults();
    QString getDefaultPath() { return settings->value(PATH).toString(); }
    void setDefaultPath(QString defaultPath) { settings->setValue(PATH, defaultPath); }
    QSize getMagnifyingGlassSize() { return settings->value(MAG_GLASS_SIZE).toSize(); }
    void setMagnifyingGlassSize(const QSize &mgs) { settings->setValue(MAG_GLASS_SIZE, mgs); }
    float getMagnifyingGlassZoom() { return settings->value(MAG_GLASS_ZOOM, 0.5).toFloat(); }
    void setMagnifyingGlassZoom(float mgz) { settings->setValue(MAG_GLASS_ZOOM, mgz); }
    bool getMagnifyingGlassCircular() { return settings->value(MAG_GLASS_CIRCULAR, false).toBool(); }
    void setMagnifyingGlassCircular(bool circular) { settings->setValue(MAG_GLASS_CIRCULAR, circular); }
    bool getMagnifyingGlassRing() { return settings->value(MAG_GLASS_RING, true).toBool(); }
    void setMagnifyingGlassRing(bool ring) { settings->setValue(MAG_GLASS_RING, ring); }
    bool getMagnifyingGlassEdgeEase() { return settings->value(MAG_GLASS_EDGE_EASE, true).toBool(); }
    void setMagnifyingGlassEdgeEase(bool ease) { settings->setValue(MAG_GLASS_EDGE_EASE, ease); }
    QSize getGotoSlideSize() { return settings->value(GO_TO_FLOW_SIZE).toSize(); }
    void setGotoSlideSize(const QSize &gss) { settings->setValue(GO_TO_FLOW_SIZE, gss); }
    float getZoomLevel() { return settings->value(ZOOM_LEVEL).toFloat(); }
    void setZoomLevel(float zl) { settings->setValue(ZOOM_LEVEL, zl); }

    // Unified enum based fitmode
    YACReader::FitMode getFitMode() { return static_cast<YACReader::FitMode>(settings->value(FITMODE, YACReader::FitMode::FullPage).toInt()); }
    void setFitMode(YACReader::FitMode fitMode) { settings->setValue(FITMODE, static_cast<int>(fitMode)); }

    // openRecent
    int getOpenRecentSize() { return settings->value("recentSize", 25).toInt(); }
    QStringList openRecentList() { return settings->value("recentFiles").toStringList(); }
    void updateOpenRecentList(QString path);
    void clearOpenRecentList() { settings->remove("recentFiles"); }

    // The comic that was shown last. "Open latest comic" needs more than the file it came
    // from: a comic opened from a library is read again with its library and its list, and
    // it never reaches `recentFiles`, which only holds the files opened on their own.
    struct LastComic {
        QString path; // the comic file, or the folder that was opened
        qulonglong libraryId = 0;
        qint64 comicId = 0;
        OpenComicSource source { OpenComicSource::Folder, 0 };
    };
    void setLastComic(const LastComic &comic);
    LastComic lastComic() const;

    FlowType getFlowType() { return (FlowType)settings->value(FLOW_TYPE_SW).toInt(); }
    void setFlowType(FlowType type) { settings->setValue(FLOW_TYPE_SW, type); }
    bool getFullScreen() { return settings->value(FULLSCREEN).toBool(); }
    void setFullScreen(bool f) { settings->setValue(FULLSCREEN, f); }

    QByteArray getGeometry() const { return settings->value(Y_WINDOW_GEOMETRY).toByteArray(); }
    void setGeometry(const QByteArray &g) { settings->setValue(Y_WINDOW_GEOMETRY, g); }
    bool getDoublePage() { return settings->value(DOUBLE_PAGE).toBool(); }
    void setDoublePage(bool b) { settings->setValue(DOUBLE_PAGE, b); }
    bool getDoubleMangaPage() { return settings->value(DOUBLE_MANGA_PAGE).toBool(); }
    void setDoubleMangaPage(bool b) { settings->setValue(DOUBLE_MANGA_PAGE, b); }
    bool getDoublePageShadow() { return settings->value(DOUBLE_PAGE_SHADOW, false).toBool(); }
    void setDoublePageShadow(bool b) { settings->setValue(DOUBLE_PAGE_SHADOW, b); }
    // spread-join: on by default. With it off the reader pairs pages exactly as it
    // always did, with no scan and no seam analysis.
    bool getSpreadJoin() { return settings->value(SPREAD_JOIN, true).toBool(); }
    void setSpreadJoin(bool b) { settings->setValue(SPREAD_JOIN, b); }
    // spread-join: continuous scroll joins spreads on its own switch, also on by
    // default, so the two view modes can be configured independently.
    bool getSpreadJoinContinuous() { return settings->value(SPREAD_JOIN_CONTINUOUS, true).toBool(); }
    void setSpreadJoinContinuous(bool b) { settings->setValue(SPREAD_JOIN_CONTINUOUS, b); }
    // spread-join: largest shared strip the detector looks for, percent of page
    // width. 12% is the calibrated default; 0 turns the overlap model off.
    int getSpreadJoinMaxOverlap() { return settings->value(SPREAD_JOIN_MAX_OVERLAP, 12).toInt(); }
    void setSpreadJoinMaxOverlap(int percent) { settings->setValue(SPREAD_JOIN_MAX_OVERLAP, percent); }
    // spread-join: how eager the paper-margin model is: 0 strict, 1 balanced
    // (the default), 2 loose, 3 custom. The overlap model has its own slider.
    int getSpreadJoinSensitivity() { return settings->value(SPREAD_JOIN_SENSITIVITY, 1).toInt(); }
    void setSpreadJoinSensitivity(int level) { settings->setValue(SPREAD_JOIN_SENSITIVITY, level); }
    // spread-join: whether the cross-page block of the tool window is shown. The
    // reader can close it; the scan never brings it back on its own.
    bool getSpreadPanelVisible() { return settings->value(SPREAD_PANEL_VISIBLE, true).toBool(); }
    void setSpreadPanelVisible(bool visible) { settings->setValue(SPREAD_PANEL_VISIBLE, visible); }
    // webtoon: off by default. Slicing a page manga by mistake would be worse
    // than reading a webtoon as whole pages.
    bool getWebtoonSlicing() { return settings->value(WEBTOON_SLICING, false).toBool(); }
    void setWebtoonSlicing(bool b) { settings->setValue(WEBTOON_SLICING, b); }
    // webtoon: a drawing flatter than this (height / width, without the empty
    // bands around it) is not shown alone.
    // 0.45 is the recommended value: on a 800 pixel page a drawing needs 360 rows
    // of its own to stand alone, so a lone speech balloon or a shout panel is
    // folded into the drawing next to it instead of taking a page turn. 0 turns
    // the rule off.
    qreal getWebtoonMinPanelAspect() { return settings->value(WEBTOON_MIN_PANEL_ASPECT, 0.45).toDouble(); }
    void setWebtoonMinPanelAspect(qreal aspect) { settings->setValue(WEBTOON_MIN_PANEL_ASPECT, aspect); }
    // webtoon: the largest change of brightness across one empty band that still
    // counts as blank. 3 is the recommended value: a scanned gutter drifts by one
    // to three grey levels, and a real gradient (hundreds of levels from one end to
    // the other) stays a drawing. 0 accepts only a perfectly even band, which on a
    // scan finds almost nothing.
    int getWebtoonBandDrift() { return settings->value(WEBTOON_BAND_DRIFT, 3).toInt(); }
    void setWebtoonBandDrift(int drift) { settings->setValue(WEBTOON_BAND_DRIFT, drift); }
    // webtoon: how close two file pages must be in width to be joined, percent.
    // 1 is the recommended value: it accepts the one or two pixels a scan moves
    // while still refusing two exports of a different width.
    int getWebtoonWidthTolerance() { return settings->value(WEBTOON_WIDTH_TOLERANCE, 1).toInt(); }
    void setWebtoonWidthTolerance(int percent) { settings->setValue(WEBTOON_WIDTH_TOLERANCE, percent); }
    // webtoon: how far the cut lines of the line editor stick out of the page on
    // each side, in screen pixels. 24 is enough to read as a line across the
    // drawing without covering the next one.
    int getWebtoonCutLineOverhang() { return qBound(0, settings->value(WEBTOON_CUT_LINE_OVERHANG, 24).toInt(), 200); }
    void setWebtoonCutLineOverhang(int pixels)
    {
        settings->setValue(WEBTOON_CUT_LINE_OVERHANG, qBound(0, pixels, 200));
    }
    // webtoon: open a book recognised as a webtoon in the processing mode. On by
    // default: a strip is read page by page, and its cuts are what the reader
    // wants to see and correct.
    bool getWebtoonProcessingAutoEnter() { return settings->value(WEBTOON_PROCESSING_AUTO_ENTER, true).toBool(); }
    void setWebtoonProcessingAutoEnter(bool enabled) { settings->setValue(WEBTOON_PROCESSING_AUTO_ENTER, enabled); }
    // ocr: recognize the dialogue of a page the reader turned, of any kind.
    bool getOcrNoteOnRotate() { return settings->value(OCR_NOTE_ON_ROTATE, true).toBool(); }
    void setOcrNoteOnRotate(bool enabled) { settings->setValue(OCR_NOTE_ON_ROTATE, enabled); }
    // webtoon: the strip of source pages beside the page in the processing mode,
    // and how wide it is. 300 px shows one page at a readable scale on most
    // screens; the reader can drag its edge.
    bool getWebtoonSourceMapVisible() { return settings->value(WEBTOON_SOURCE_MAP_VISIBLE, true).toBool(); }
    void setWebtoonSourceMapVisible(bool visible) { settings->setValue(WEBTOON_SOURCE_MAP_VISIBLE, visible); }
    int getWebtoonSourceMapWidth() { return qBound(96, settings->value(WEBTOON_SOURCE_MAP_WIDTH, 300).toInt(), 900); }
    void setWebtoonSourceMapWidth(int pixels) { settings->setValue(WEBTOON_SOURCE_MAP_WIDTH, qBound(96, pixels, 900)); }
    // webtoon: the strip follows the page on screen: it becomes as wide as the
    // page's height allows, up to the width above, so a tall page is seen whole
    // beside the reading page. Dragging the edge turns this off.
    bool getWebtoonSourceMapFit() { return settings->value(WEBTOON_SOURCE_MAP_FIT, true).toBool(); }
    void setWebtoonSourceMapFit(bool fit) { settings->setValue(WEBTOON_SOURCE_MAP_FIT, fit); }
    // webtoon: the middle view of the processing mode. The sliced page is the
    // default; the whole source page is the way to cut across two drawings.
    bool getWebtoonViewSource() { return settings->value(WEBTOON_VIEW_SOURCE, false).toBool(); }
    void setWebtoonViewSource(bool source) { settings->setValue(WEBTOON_VIEW_SOURCE, source); }
    // webtoon: the provisional slice window around the page on screen, in file
    // pages. 10 is the default; 0 turns the provisional table off.
    int getWebtoonViewWindowPages() { return qBound(0, settings->value(WEBTOON_VIEW_WINDOW_PAGES, 10).toInt(), 20); }
    void setWebtoonViewWindowPages(int pages)
    {
        settings->setValue(WEBTOON_VIEW_WINDOW_PAGES, qBound(0, pages, 20));
    }
    // webtoon: every view keeps its own display. Browsing the sliced pages,
    // browsing the original pages, the manual cut's sliced page and the manual
    // cut's whole page each store their fit and their width, and none of them
    // ever writes the reader's own fit and zoom. The browsing sliced page opens
    // like a page manga (fit page); the original pages open fit page; the cut's
    // sliced page opens fit page; the cut's whole page opens fit page at 100, which
    // is "one original page is whole".
    int getWebtoonReadSliceFit() { return webtoonFitMode(WEBTOON_READ_SLICE_FIT); }
    void setWebtoonReadSliceFit(int fit) { settings->setValue(WEBTOON_READ_SLICE_FIT, fit); }
    int getWebtoonReadSliceZoom() { return qBound(30, settings->value(WEBTOON_READ_SLICE_ZOOM, 100).toInt(), 500); }
    void setWebtoonReadSliceZoom(int percent) { settings->setValue(WEBTOON_READ_SLICE_ZOOM, qBound(30, percent, 500)); }
    int getWebtoonReadWholeFit() { return qBound(0, settings->value(WEBTOON_READ_WHOLE_FIT, 2).toInt(), 3); }
    void setWebtoonReadWholeFit(int fit) { settings->setValue(WEBTOON_READ_WHOLE_FIT, qBound(0, fit, 3)); }
    int getWebtoonReadWholeZoom() { return qBound(30, settings->value(WEBTOON_READ_WHOLE_ZOOM, 100).toInt(), 500); }
    void setWebtoonReadWholeZoom(int percent) { settings->setValue(WEBTOON_READ_WHOLE_ZOOM, qBound(30, percent, 500)); }
    int getWebtoonCutSliceFit() { return webtoonFitMode(WEBTOON_CUT_SLICE_FIT); }
    void setWebtoonCutSliceFit(int fit) { settings->setValue(WEBTOON_CUT_SLICE_FIT, fit); }
    int getWebtoonCutSliceZoom() { return qBound(30, settings->value(WEBTOON_CUT_SLICE_ZOOM, 100).toInt(), 500); }
    void setWebtoonCutSliceZoom(int percent) { settings->setValue(WEBTOON_CUT_SLICE_ZOOM, qBound(30, percent, 500)); }
    int getWebtoonCutWholeFit() { return qBound(0, settings->value(WEBTOON_CUT_WHOLE_FIT, 2).toInt(), 3); }
    void setWebtoonCutWholeFit(int fit) { settings->setValue(WEBTOON_CUT_WHOLE_FIT, qBound(0, fit, 3)); }
    int getWebtoonCutWholeZoom() { return qBound(30, settings->value(WEBTOON_CUT_WHOLE_ZOOM, 100).toInt(), 500); }
    void setWebtoonCutWholeZoom(int percent) { settings->setValue(WEBTOON_CUT_WHOLE_ZOOM, qBound(30, percent, 500)); }
    // webtoon: the size the reader gave the floating panel; an invalid size until
    // it is dragged by its corner.
    QSize getWebtoonPanelSize() { return settings->value(WEBTOON_PANEL_SIZE, QSize()).toSize(); }
    void setWebtoonPanelSize(const QSize &size) { settings->setValue(WEBTOON_PANEL_SIZE, size); }
    bool getWebtoonPanelSizeSet() { return settings->value(WEBTOON_PANEL_SIZE_SET, false).toBool(); }
    void setWebtoonPanelSizeSet(bool set) { settings->setValue(WEBTOON_PANEL_SIZE_SET, set); }
    // webtoon: how many pages the two relative jumps move by default. 10 after
    // slicing, where a page is a drawing; 5 in the normal reader, where a page
    // is a whole file page.
    int getWebtoonJumpStep() { return qBound(1, settings->value(WEBTOON_JUMP_STEP, 10).toInt(), 999); }
    void setWebtoonJumpStep(int step) { settings->setValue(WEBTOON_JUMP_STEP, qBound(1, step, 999)); }
    int getReaderJumpStep() { return qBound(1, settings->value(READER_JUMP_STEP, 5).toInt(), 999); }
    void setReaderJumpStep(int step) { settings->setValue(READER_JUMP_STEP, qBound(1, step, 999)); }
    // reader: the field the go-to window opens on when it does not remember:
    // 0 is the page number, 1 the relative jump.
    int getReaderGotoDefaultField() { return qBound(0, settings->value(READER_GOTO_DEFAULT_FIELD, 0).toInt(), 1); }
    void setReaderGotoDefaultField(int field) { settings->setValue(READER_GOTO_DEFAULT_FIELD, qBound(0, field, 1)); }
    bool getReaderGotoRememberField() { return settings->value(READER_GOTO_REMEMBER_FIELD, false).toBool(); }
    void setReaderGotoRememberField(bool remember) { settings->setValue(READER_GOTO_REMEMBER_FIELD, remember); }
    // -1 is "never answered"; the value is kept when the checkbox is cleared.
    int getReaderGotoLastField()
    {
        const int field = settings->value(READER_GOTO_LAST_FIELD, -1).toInt();
        return (field == 0 || field == 1) ? field : -1;
    }
    void setReaderGotoLastField(int field)
    {
        if (field < 0) {
            settings->remove(READER_GOTO_LAST_FIELD);
        } else {
            settings->setValue(READER_GOTO_LAST_FIELD, qBound(0, field, 1));
        }
    }
    bool getReaderGotoKeepOpen() { return settings->value(READER_GOTO_KEEP_OPEN, false).toBool(); }
    void setReaderGotoKeepOpen(bool keepOpen) { settings->setValue(READER_GOTO_KEEP_OPEN, keepOpen); }
    bool getReaderGotoHelpCollapsed() { return settings->value(READER_GOTO_HELP_COLLAPSED, false).toBool(); }
    void setReaderGotoHelpCollapsed(bool collapsed) { settings->setValue(READER_GOTO_HELP_COLLAPSED, collapsed); }
    // webtoon: the unit the go-to window opens on, remembered from the last time
    // the reader navigated: 0 is the page of the file, 1 the sliced page. -1 is
    // "never answered", so a fresh profile opens on the sliced page when the
    // numbers exist and on the file page when they do not.
    int getWebtoonGotoUnit()
    {
        const int unit = settings->value(WEBTOON_GOTO_UNIT, -1).toInt();
        return (unit == 0 || unit == 1) ? unit : -1;
    }
    // -1 forgets the answer, which is how a fresh profile behaves.
    void setWebtoonGotoUnit(int unit)
    {
        if (unit < 0) {
            settings->remove(WEBTOON_GOTO_UNIT);
        } else {
            settings->setValue(WEBTOON_GOTO_UNIT, qBound(0, unit, 1));
        }
    }
    // webtoon: what Ctrl+S does in the manual cut. Save and stay is the default:
    // the key writes the layer and the reader stays where they are; save and exit
    // makes it the panel's save-and-exit button.
    bool getWebtoonCutSaveAndExit() { return settings->value(WEBTOON_CUT_SAVE_AND_EXIT, false).toBool(); }
    void setWebtoonCutSaveAndExit(bool leave) { settings->setValue(WEBTOON_CUT_SAVE_AND_EXIT, leave); }
    // webtoon: ask before an implicit exit of the manual cut discards or saves
    // unsaved work. On by default; the prompt's "Do not ask again" clears it and
    // the options dialog sets it back.
    bool getWebtoonCutAskUnsaved() { return settings->value(WEBTOON_CUT_ASK_UNSAVED, true).toBool(); }
    void setWebtoonCutAskUnsaved(bool ask) { settings->setValue(WEBTOON_CUT_ASK_UNSAVED, ask); }
    // webtoon: the answer "Do not ask again" remembered. Save is the default.
    WebtoonCutUnsavedAnswer getWebtoonCutUnsavedAnswer()
    {
        return settings->value(WEBTOON_CUT_UNSAVED_ANSWER, int(WebtoonCutSaves)).toInt() ==
                        int(WebtoonCutDiscards)
                ? WebtoonCutDiscards
                : WebtoonCutSaves;
    }
    void setWebtoonCutUnsavedAnswer(WebtoonCutUnsavedAnswer answer)
    {
        settings->setValue(WEBTOON_CUT_UNSAVED_ANSWER, int(answer));
    }
    // webtoon: while the manual cut is open, the wheel and the bare Up/Down keys
    // scroll the frozen page and never change its slice. Both are on by default;
    // Left/Right stay the deliberate page turn (W118).
    bool getWebtoonCutWheelScrollsOnly() { return settings->value(WEBTOON_CUT_WHEEL_SCROLLS_ONLY, true).toBool(); }
    void setWebtoonCutWheelScrollsOnly(bool scrollOnly) { settings->setValue(WEBTOON_CUT_WHEEL_SCROLLS_ONLY, scrollOnly); }
    bool getWebtoonCutArrowsScrollOnly() { return settings->value(WEBTOON_CUT_ARROWS_SCROLL_ONLY, true).toBool(); }
    void setWebtoonCutArrowsScrollOnly(bool scrollOnly) { settings->setValue(WEBTOON_CUT_ARROWS_SCROLL_ONLY, scrollOnly); }
    // webtoon: what happens to the blank band between two drawings. Compressed
    // by default: the white of a webtoon is its own, and the padding an export
    // leaves around the seam makes a joined drawing look split. `Keep` shows the
    // band and cuts through its middle instead.
    Webtoon::GapMode getWebtoonGapMode()
    {
        if (settings->contains(WEBTOON_GAP_MODE)) {
            return settings->value(WEBTOON_GAP_MODE).toInt() == int(Webtoon::GapMode::Keep) ? Webtoon::GapMode::Keep
                                                                                            : Webtoon::GapMode::Compress;
        }
        // The boolean this replaced: true meant the band stayed on the page.
        if (settings->contains(WEBTOON_KEEP_GAPS)) {
            return settings->value(WEBTOON_KEEP_GAPS).toBool() ? Webtoon::GapMode::Keep : Webtoon::GapMode::Compress;
        }
        return Webtoon::GapMode::Compress;
    }
    void setWebtoonGapMode(Webtoon::GapMode mode) { settings->setValue(WEBTOON_GAP_MODE, int(mode)); }
    // webtoon: how much blank a compressed band keeps on each side of a drawing.
    // The fixed margin is the default: a webtoon is drawn edge to edge, so the
    // reader wants a hairline of paper on each side of a blank, not a share of the
    // page that grows with the export. A share of the page is still offered for a
    // book whose pages are not all the same width.
    Webtoon::GapMarginMode getWebtoonGapMarginMode()
    {
        return settings->value(WEBTOON_GAP_MARGIN_MODE, int(Webtoon::GapMarginMode::Fixed)).toInt() ==
                        int(Webtoon::GapMarginMode::Percent)
                ? Webtoon::GapMarginMode::Percent
                : Webtoon::GapMarginMode::Fixed;
    }
    void setWebtoonGapMarginMode(Webtoon::GapMarginMode mode)
    {
        settings->setValue(WEBTOON_GAP_MARGIN_MODE, int(mode));
    }
    int getWebtoonGapMarginPixels() { return qBound(0, settings->value(WEBTOON_GAP_MARGIN_PIXELS, 5).toInt(), 100); }
    void setWebtoonGapMarginPixels(int pixels) { settings->setValue(WEBTOON_GAP_MARGIN_PIXELS, qBound(0, pixels, 100)); }
    qreal getWebtoonGapMarginPercent()
    {
        return qBound(0.0, settings->value(WEBTOON_GAP_MARGIN_PERCENT, 2.0).toDouble(), 10.0);
    }
    void setWebtoonGapMarginPercent(qreal percent)
    {
        settings->setValue(WEBTOON_GAP_MARGIN_PERCENT, qBound(0.0, percent, 10.0));
    }
    // webtoon: the tallest a page may be, as a multiple of its width, even when
    // the artwork continues. A very tall page is cut at an empty band inside it,
    // so a comic exported as very long pages still reads in screen-sized steps.
    // 2.0 is the recommended value; 0 turns the rule off.
    qreal getWebtoonPageAspect() { return qBound(0.0, settings->value(WEBTOON_PAGE_ASPECT, 2.0).toDouble(), 4.0); }
    void setWebtoonPageAspect(qreal aspect) { settings->setValue(WEBTOON_PAGE_ASPECT, qBound(0.0, aspect, 4.0)); }
    // webtoon: the floating panel of the converted reader. It is part of the
    // converted view and shows by itself; the reader can hide it from its own
    // close button or from the View menu and the choice is remembered. (-1, -1)
    // puts it at its default corner.
    bool getWebtoonPanelVisible() { return settings->value(WEBTOON_PANEL_VISIBLE, true).toBool(); }
    void setWebtoonPanelVisible(bool visible) { settings->setValue(WEBTOON_PANEL_VISIBLE, visible); }
    QPoint getWebtoonPanelPosition() { return settings->value(WEBTOON_PANEL_POS, QPoint(-1, -1)).toPoint(); }
    void setWebtoonPanelPosition(const QPoint &position) { settings->setValue(WEBTOON_PANEL_POS, position); }
    // The same place, kept as a fraction of the reader so it survives a window
    // of another size. (-1, -1) is the default corner, which is also what an
    // untouched or reset panel keeps; the absolute key above is only read once,
    // to migrate a position stored by an older build.
    QPointF getWebtoonPanelPositionFraction()
    {
        return settings->value(WEBTOON_PANEL_POS_FRACTION, QPointF(-1, -1)).toPointF();
    }
    void setWebtoonPanelPositionFraction(const QPointF &fraction)
    {
        settings->setValue(WEBTOON_PANEL_POS_FRACTION, fraction);
    }
    qreal getWebtoonPanelOpacity() { return qBound(0.35, settings->value(WEBTOON_PANEL_OPACITY, 0.55).toDouble(), 1.0); }
    void setWebtoonPanelOpacity(qreal opacity) { settings->setValue(WEBTOON_PANEL_OPACITY, opacity); }
    bool getWebtoonPanelFade() { return settings->value(WEBTOON_PANEL_FADE, true).toBool(); }
    void setWebtoonPanelFade(bool fade) { settings->setValue(WEBTOON_PANEL_FADE, fade); }
    // webtoon: where the cut data of a comic is written. The file next to the
    // comic is the default: it travels with the book and can be read by a script,
    // which is what a data set is made of. The library database still reads as a
    // fallback whatever this says, so turning it off never hides a book that was
    // already measured.
    bool getWebtoonDataDatabase() { return settings->value(WEBTOON_DATA_DATABASE, false).toBool(); }
    bool getWebtoonDataSidecar() { return settings->value(WEBTOON_DATA_SIDECAR, true).toBool() || !getWebtoonDataDatabase(); }
    // At least one place has to keep the data; asking for neither keeps the file.
    void setWebtoonDataStorage(bool database, bool sidecar)
    {
        if (!database && !sidecar) {
            sidecar = true;
        }
        settings->setValue(WEBTOON_DATA_DATABASE, database);
        settings->setValue(WEBTOON_DATA_SIDECAR, sidecar);
    }
    // webtoon: whether the measurement travels inside the cut file. Off by
    // default: it is 6 to 15 MB per book, it is not a label, and the per-user
    // cache already makes a reopen instant on the machine that measured it.
    bool getWebtoonDataMeasurement() { return settings->value(WEBTOON_DATA_MEASUREMENT, false).toBool(); }
    void setWebtoonDataMeasurement(bool embed) { settings->setValue(WEBTOON_DATA_MEASUREMENT, embed); }
    // webtoon: the reader asked the sweep over the rest of the book to wait. The
    // manual cut suspends it too, without changing this preference.
    bool getWebtoonSweepPaused() { return settings->value(WEBTOON_SWEEP_PAUSED, false).toBool(); }
    void setWebtoonSweepPaused(bool paused) { settings->setValue(WEBTOON_SWEEP_PAUSED, paused); }
    // webtoon: whether a run whose *measured* seam changed after it was published
    // is cut again from its first page. On by default: the seam is a measurement,
    // and a page cut before it is a guess the reader keeps forever otherwise. Off
    // is for a reader who would rather never see a page change. A seam the reader
    // set is a page boundary on the table and never re-cuts the page above it,
    // whatever this says; off keeps that join from changing a page at all.
    bool getWebtoonRecutOnSeam() { return settings->value(WEBTOON_RECUT_ON_SEAM, true).toBool(); }
    void setWebtoonRecutOnSeam(bool recut) { settings->setValue(WEBTOON_RECUT_ON_SEAM, recut); }
    // webtoon: retired setting, kept only so an old settings file still reads.
    // Nothing in the reader uses it any more: the page shape is no longer a
    // setting, the drawings decide it. Do not re-enable without the rule it was
    // written for.
    qreal getWebtoonAspect() { return settings->value(WEBTOON_ASPECT, 1.4).toDouble(); }
    void setWebtoonAspect(qreal aspect) { settings->setValue(WEBTOON_ASPECT, aspect); }
    // webtoon: the floating panel that shows the dialogue of a page that was
    // turned sideways. (-1, -1) puts it at its default corner.
    QPoint getWebtoonTextPanelPosition() { return settings->value(WEBTOON_TEXT_PANEL_POS, QPoint(-1, -1)).toPoint(); }
    void setWebtoonTextPanelPosition(const QPoint &position) { settings->setValue(WEBTOON_TEXT_PANEL_POS, position); }
    // The same place, kept as a fraction of the reader: the note is sized by its
    // own text, so an absolute place stored in a larger window lands somewhere
    // else after the window changes. (-1, -1) is the page-gap rule; the absolute
    // key above is only read once, to migrate a position of an older build.
    QPointF getWebtoonTextPanelPositionFraction()
    {
        return settings->value(WEBTOON_TEXT_PANEL_POS_FRACTION, QPointF(-1, -1)).toPointF();
    }
    void setWebtoonTextPanelPositionFraction(const QPointF &fraction)
    {
        settings->setValue(WEBTOON_TEXT_PANEL_POS_FRACTION, fraction);
    }
    bool getContinuousScroll() { return settings->value(CONTINUOUS_SCROLL, false).toBool(); }
    void setContinuousScroll(bool b) { settings->setValue(CONTINUOUS_SCROLL, b); }
    bool getEnlargeImages() { return settings->value(ENLARGE_IMAGES, true).toBool(); }
    void setEnlargeImages(bool b) { settings->setValue(ENLARGE_IMAGES, b); }

    QColor getBackgroundColor(const QColor &color) { return settings->value(BACKGROUND_COLOR, color).value<QColor>(); }
    void setBackgroundColor(const QColor &color) { settings->setValue(BACKGROUND_COLOR, color); }
    bool getShowToolbars() { return settings->value(SHOW_TOOLBARS).toBool(); }
    void setShowToolbars(bool b) { settings->setValue(SHOW_TOOLBARS, b); }
    // history: the side the panel of what was read comes from
    int getHistoryPanelSide() { return settings->value(HISTORY_PANEL_SIDE, YACReader::HistoryPanelOnTheLeft).toInt(); }
    void setHistoryPanelSide(int side) { settings->setValue(HISTORY_PANEL_SIDE, side); }
    bool getShowInformation() { return settings->value(SHOW_INFO, false).toBool(); }
    void setShowInformation(bool b) { settings->setValue(SHOW_INFO, b); }
    bool getShowTimeInInformation() { return settings->value(SHOW_TIME_IN_INFO, true).toBool(); }
    void setShowTimeInInformation(bool b) { settings->setValue(SHOW_TIME_IN_INFO, b); }
    QDate getLastVersionCheck() { return settings->value(LAST_VERSION_CHECK).toDate(); }
    void setLastVersionCheck(const QDate &date) { settings->setValue(LAST_VERSION_CHECK, date); }
    int getNumDaysBetweenVersionChecks() { return settings->value(NUM_DAYS_BETWEEN_VERSION_CHECKS, 1).toInt(); }
    void setNumDaysBetweenVersionChecks(int days) { return settings->setValue(NUM_DAYS_BETWEEN_VERSION_CHECKS, days); }
    bool getQuickNaviMode() { return settings->value(QUICK_NAVI_MODE).toBool(); }
    bool getDisableShowOnMouseOver() { return settings->value(DISABLE_MOUSE_OVER_GOTO_FLOW).toBool(); }
    bool getUseSoftwareGoToFlow() { return settings->value(USE_SOFTWARE_GO_TO_FLOW, false).toBool(); }
    void setUseSoftwareGoToFlow(bool b) { settings->setValue(USE_SOFTWARE_GO_TO_FLOW, b); }
    bool getDoNotTurnPageOnScroll() { return settings->value(DO_NOT_TURN_PAGE_ON_SCROLL, false).toBool(); }
    bool getUseSingleScrollStepToTurnPage() { return settings->value(USE_SINGLE_SCROLL_STEP_TO_TURN_PAGE, false).toBool(); }
    void setDisableScrollAnimation(bool b) { settings->setValue(DISABLE_SCROLL_ANIMATION, b); }
    bool getDisableScrollAnimation()
    {
#ifdef Q_OS_MACOS
        auto defaultValue = true;
#else
        auto defaultValue = false;
#endif

        return settings->value(DISABLE_SCROLL_ANIMATION, defaultValue).toBool();
    }

    MouseMode getMouseMode() { return static_cast<MouseMode>(settings->value(MOUSE_MODE, MouseMode::Normal).toInt()); }
    void setMouseMode(MouseMode mouseMode) { settings->setValue(MOUSE_MODE, static_cast<int>(mouseMode)); }

    EscapeKeyBehavior getEscapeKeyBehavior() { return static_cast<EscapeKeyBehavior>(settings->value(ESCAPE_KEY_BEHAVIOR, EscapeKeyBehavior::EscapeQuits).toInt()); }
    void setEscapeKeyBehavior(EscapeKeyBehavior behavior) { settings->setValue(ESCAPE_KEY_BEHAVIOR, static_cast<int>(behavior)); }

    ScaleMethod getScalingMethod() { return static_cast<ScaleMethod>(settings->value(SCALING_METHOD, static_cast<int>(ScaleMethod::Lanczos)).toInt()); }
    void setScalingMethod(ScaleMethod method) { settings->setValue(SCALING_METHOD, static_cast<int>(method)); }
};

}

#endif
