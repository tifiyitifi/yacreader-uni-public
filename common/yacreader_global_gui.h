#ifndef __YACREADER_GLOBAL_GUI_H
#define __YACREADER_GLOBAL_GUI_H

#include "library_ids.h"
#include "yacreader_global.h"

#include <QMimeData>
#include <QWidget>

// TODO use constexpr auto instead of #define

#define PATH "PATH"
#define UI_LANGUAGE "UI_LANGUAGE"
#define MAG_GLASS_SIZE "MAG_GLASS_SIZE"
#define MAG_GLASS_ZOOM "MAG_GLASS_ZOOM"
#define MAG_GLASS_CIRCULAR "MAG_GLASS_CIRCULAR"
#define MAG_GLASS_RING "MAG_GLASS_RING"
#define MAG_GLASS_EDGE_EASE "MAG_GLASS_EDGE_EASE"
#define ZOOM_LEVEL "ZOOM_LEVEL"
#define SLIDE_SIZE "SLIDE_SIZE"
#define GO_TO_FLOW_SIZE "GO_TO_FLOW_SIZE"
#define FLOW_TYPE_SW "FLOW_TYPE_SW"
#define FITMODE "FITMODE"
#define FLOW_TYPE "FLOW_TYPE"
#define FULLSCREEN "FULLSCREEN"
#define Y_WINDOW_GEOMETRY "GEOMETRY"
#define CLOSE_TO_TRAY "CLOSE_TO_TRAY"
#define CLOSE_TO_TRAY_NOTIFIED "CLOSE_TO_TRAY_NOTIFIED"
#define START_TO_TRAY "START_TO_TRAY"
#define DOUBLE_PAGE "DOUBLE_PAGE"
#define DOUBLE_MANGA_PAGE "DOUBLE_MANGA_PAGE"
#define DOUBLE_PAGE_SHADOW "DOUBLE_PAGE_SHADOW"
// spread-join: show two halves of a page manga spread as one picture
#define SPREAD_JOIN "SPREAD_JOIN"
// spread-join: the same, inside continuous scroll mode (independent of the one above)
#define SPREAD_JOIN_CONTINUOUS "SPREAD_JOIN_CONTINUOUS"
// spread-join: largest shared strip the detector accepts, in percent of the page width
#define SPREAD_JOIN_MAX_OVERLAP "SPREAD_JOIN_MAX_OVERLAP"
// spread-join: how eager the paper-margin model is: 0 strict, 1 balanced
// (default), 2 loose, 3 custom. The overlap model is unaffected.
#define SPREAD_JOIN_SENSITIVITY "SPREAD_JOIN_SENSITIVITY"
// spread-join: whether the cross-page block of the tool window is shown; the
// reader can close it and bring it back, the choice is kept
#define SPREAD_PANEL_VISIBLE "SPREAD_PANEL_VISIBLE"
// webtoon: turn a long strip into pages, drawing by drawing (formerly "slice
// webtoons into pages")
#define WEBTOON_SLICING "WEBTOON_SLICING"
// webtoon: retired. The old fixed page shape, replaced by the page limit and the
// smallest drawing. Kept so a settings file written by an older build is not
// rewritten, and because the uniform fallback still uses its value; the options
// dialog no longer shows it.
#define WEBTOON_ASPECT "WEBTOON_ASPECT"
// webtoon: retired, replaced by WEBTOON_PAGE_HEIGHT_RATIO, itself retired. Kept so
// a settings file written by an older build is not rewritten; the default is
// removed from the file on the first run of this version.
#define WEBTOON_MAX_PAGE_HEIGHT "WEBTOON_MAX_PAGE_HEIGHT"
// webtoon: the version of the cutting defaults below. A settings file written by
// an older version is migrated once, so the values the reader used to have to
// tune by hand are replaced by the set that works for most books.
#define WEBTOON_SETTINGS_VERSION "WEBTOON_SETTINGS_VERSION"
// webtoon: retired. The page self-check it listed is gone: a drawing the slicer
// cannot find a boundary in is left as tall as it is, however tall that is. Kept
// as a key so an old settings file can be cleaned up.
#define WEBTOON_PAGE_HEIGHT_RATIO "WEBTOON_PAGE_HEIGHT_RATIO"
// webtoon: a drawing flatter than this (height / width) is folded into a
// neighbour instead of getting a page of its own (0 - 1.0, 0 turns it off).
#define WEBTOON_MIN_PANEL_ASPECT "WEBTOON_MIN_PANEL_ASPECT"
// webtoon: the largest change of brightness allowed across one empty band, in
// grey levels (0 - 64). A slow gradient is a picture, not a blank; a scan's
// uneven paper is not. A bigger value cuts more, a smaller one cuts less.
#define WEBTOON_BAND_DRIFT "WEBTOON_BAND_DRIFT"
// webtoon: how close two file pages must be in width to be joined, in percent
// (0 - 10)
#define WEBTOON_WIDTH_TOLERANCE "WEBTOON_WIDTH_TOLERANCE"
// webtoon: what happens to the blank band between two drawings: 0 compresses it
// to a small margin (the default), 1 keeps it and cuts through its middle.
#define WEBTOON_GAP_MODE "WEBTOON_GAP_MODE"
// webtoon: how much blank a compressed band keeps on each side of a drawing:
// 0 counts in stored pixels (the default), 1 as a share of the page width.
#define WEBTOON_GAP_MARGIN_MODE "WEBTOON_GAP_MARGIN_MODE"
// webtoon: the margin in stored pixels (0 - 100). 5 is the default: a webtoon is
// drawn edge to edge, so the reader wants a hairline, not a band of paper.
#define WEBTOON_GAP_MARGIN_PIXELS "WEBTOON_GAP_MARGIN_PIXELS"
// webtoon: the margin as a share of the page width (0 - 10 percent). 2 is the
// value the margin had before it became a setting.
#define WEBTOON_GAP_MARGIN_PERCENT "WEBTOON_GAP_MARGIN_PERCENT"
// webtoon: how far a cut line of the line editor sticks out of the page on each
// side, in screen pixels (0 - 200). 24 is the default: enough to read as a line
// across the page, small enough not to cover a neighbour.
#define WEBTOON_CUT_LINE_OVERHANG "WEBTOON_CUT_LINE_OVERHANG"
// webtoon: open a book recognised as a webtoon in the processing mode, with the
// line editor and the source strip, instead of plain browsing.
#define WEBTOON_PROCESSING_AUTO_ENTER "WEBTOON_PROCESSING_AUTO_ENTER"
// webtoon: the strip of source pages beside the page in the processing mode.
#define WEBTOON_SOURCE_MAP_VISIBLE "WEBTOON_SOURCE_MAP_VISIBLE"
// webtoon: its width in pixels, and the width of the page area of the strip.
#define WEBTOON_SOURCE_MAP_WIDTH "WEBTOON_SOURCE_MAP_WIDTH"
// webtoon: make the strip as wide as the page on screen needs to be seen whole,
// up to the width above.
#define WEBTOON_SOURCE_MAP_FIT "WEBTOON_SOURCE_MAP_FIT"
// webtoon: the middle view of the processing mode: 0 shows the sliced page (the
// default), 1 the whole source page.
#define WEBTOON_VIEW_SOURCE "WEBTOON_VIEW_SOURCE"
// webtoon: how many file pages ahead of the reader the display-only provisional
// slice table covers while the book is still being measured. 0 turns it off and
// shows the whole page until the formal table reaches it.
#define WEBTOON_VIEW_WINDOW_PAGES "WEBTOON_VIEW_WINDOW_PAGES"
// webtoon: each of the five displays keeps its own fit and zoom: browsing the
// sliced pages, browsing the original pages, the manual cut's sliced page, and
// the manual cut's original/whole page (a fit plus a zoom where 100 is the fit
// page). None of them writes the reader's own fit and zoom.
#define WEBTOON_READ_SLICE_FIT "WEBTOON_READ_SLICE_FIT"
#define WEBTOON_READ_SLICE_ZOOM "WEBTOON_READ_SLICE_ZOOM"
#define WEBTOON_READ_WHOLE_FIT "WEBTOON_READ_WHOLE_FIT"
#define WEBTOON_READ_WHOLE_ZOOM "WEBTOON_READ_WHOLE_ZOOM"
#define WEBTOON_CUT_SLICE_FIT "WEBTOON_CUT_SLICE_FIT"
#define WEBTOON_CUT_SLICE_ZOOM "WEBTOON_CUT_SLICE_ZOOM"
#define WEBTOON_CUT_WHOLE_FIT "WEBTOON_CUT_WHOLE_FIT"
#define WEBTOON_CUT_WHOLE_ZOOM "WEBTOON_CUT_WHOLE_ZOOM"
// webtoon: the size of the floating panel, (-1, -1) while the reader has not
// resized it.
#define WEBTOON_PANEL_SIZE "WEBTOON_PANEL_SIZE"
// webtoon: whether that size is the reader's own. An older build wrote its
// default on every hide, so a stored size without this flag is not trusted: the
// panel opens at its natural height once and only the grip sets the flag. This
// is what keeps a user's size across upgrades.
#define WEBTOON_PANEL_SIZE_SET "WEBTOON_PANEL_SIZE_SET"
// webtoon: the default number of pages of a relative jump, in the processing
// mode and in the normal reader.
#define WEBTOON_JUMP_STEP "WEBTOON_JUMP_STEP"
#define READER_JUMP_STEP "READER_JUMP_STEP"
// reader: the field `G` opens on. 0 is the page number, 1 the relative jump.
// The choice in the window overrides it while "remember" is on.
#define READER_GOTO_DEFAULT_FIELD "READER_GOTO_DEFAULT_FIELD"
// reader: whether the go-to window opens on the field the reader used last
// instead of the default above.
#define READER_GOTO_REMEMBER_FIELD "READER_GOTO_REMEMBER_FIELD"
// reader: the field the go-to window was last left on; kept when "remember" is
// turned off, so turning it back on restores the answer.
#define READER_GOTO_LAST_FIELD "READER_GOTO_LAST_FIELD"
// reader: whether a jump in the go-to window leaves it open for the next one.
#define READER_GOTO_KEEP_OPEN "READER_GOTO_KEEP_OPEN"
// reader: the go-to window's help block is folded; false (the default) means it
// is shown.
#define READER_GOTO_HELP_COLLAPSED "READER_GOTO_HELP_COLLAPSED"
// webtoon: the unit the reader last navigated in, so `G` opens on the field they
// used: 0 is the page of the file, 1 the sliced page. Nothing is written until
// the reader navigates, which is what lets a fresh profile open on the sliced
// page when it exists.
#define WEBTOON_GOTO_UNIT "WEBTOON_GOTO_UNIT"
// webtoon: what Ctrl+S does while the manual cut is open: false saves and stays
// (the default), true saves and leaves, like the panel's save-and-exit button.
#define WEBTOON_CUT_SAVE_AND_EXIT "WEBTOON_CUT_SAVE_AND_EXIT"
// ocr: show the dialogue note over a page the reader has turned, of any kind,
// and not only over a webtoon slice. On by default; a reader who does not want
// recognition to start on a turn turns it off from the View menu.
#define OCR_NOTE_ON_ROTATE "OCR_NOTE_ON_ROTATE"
// webtoon: ask before an implicit exit of the manual cut throws unsaved work away
// (Escape, the manual-cut switch, closing the reader). On by default.
#define WEBTOON_CUT_ASK_UNSAVED "WEBTOON_CUT_ASK_UNSAVED"
// webtoon: the answer remembered by "Do not ask again": 0 saves, 1 discards.
#define WEBTOON_CUT_UNSAVED_ANSWER "WEBTOON_CUT_UNSAVED_ANSWER"
// webtoon: while the manual cut is open, the wheel and bare Up/Down scroll the
// frozen page and never turn it to another slice. Both are on by default: the
// page a reader is editing is long, and a nudge at its edge used to change the
// page under the draft. Left/Right stay the deliberate way to turn.
#define WEBTOON_CUT_WHEEL_SCROLLS_ONLY "WEBTOON_CUT_WHEEL_SCROLLS_ONLY"
#define WEBTOON_CUT_ARROWS_SCROLL_ONLY "WEBTOON_CUT_ARROWS_SCROLL_ONLY"
// webtoon: the tallest a page may be, as a multiple of its width, even when the
// artwork continues and no page limit applies. A very tall page is cut at an
// empty band inside it; 0 turns the rule off.
#define WEBTOON_PAGE_ASPECT "WEBTOON_PAGE_ASPECT"
// webtoon: the share of the page width the smallest drawing needs, as a height
// divided by the width. A drawing flatter than this folds into the page next to
// it instead of taking a page turn of its own.
#define WEBTOON_MIN_PANEL_ASPECT "WEBTOON_MIN_PANEL_ASPECT"
// webtoon: retired. The "leave a page long rather than cut a drawing" boolean;
// the slicer decides that from the evidence now, so the key is read by nobody and
// never written again.
#define WEBTOON_KEEP_LONG_PAGE "WEBTOON_KEEP_LONG_PAGE"
// webtoon: retired. The dialogue rows are always measured with the page now: a cut
// never crosses a line of text, and there is no switch to turn that off.
#define WEBTOON_TEXT_SOURCE "WEBTOON_TEXT_SOURCE"
// webtoon: retired. The boolean the gap mode replaced; only read once, to map an
// older settings file onto WEBTOON_GAP_MODE. Never written again.
#define WEBTOON_KEEP_GAPS "WEBTOON_KEEP_GAPS"
// webtoon: retired. The empty bands are measured from the edges now, not from a
// stored colour profile; the key is kept so an old settings file still reads.
// Nothing writes it and nothing reads it.
#define WEBTOON_COLOR_PROFILE "WEBTOON_COLOR_PROFILE"
// webtoon: retired, like WEBTOON_COLOR_PROFILE: the empty bands are compressed
// by default and the background window is an exception list, so there is no
// colour to adopt automatically. Kept only so old settings files still load.
#define WEBTOON_BACKGROUND_DOMINANCE "WEBTOON_BACKGROUND_DOMINANCE"
// webtoon: retired, same reason as WEBTOON_BACKGROUND_DOMINANCE.
#define WEBTOON_BACKGROUND_FACTOR "WEBTOON_BACKGROUND_FACTOR"
// webtoon: whether the floating panel of the converted reader is shown
#define WEBTOON_PANEL_VISIBLE "WEBTOON_PANEL_VISIBLE"
// webtoon: where the floating panel was left; (-1, -1) is the default corner
#define WEBTOON_PANEL_POS "WEBTOON_PANEL_POS"
// webtoon: where the floating panel was left, as a fraction of the reader, so a
// larger or smaller window puts it in the same relative place. (-1, -1) is the
// default corner; this key replaces WEBTOON_PANEL_POS.
#define WEBTOON_PANEL_POS_FRACTION "WEBTOON_PANEL_POS_FRACTION"
// webtoon: how opaque the floating panel is while it does not have the focus
#define WEBTOON_PANEL_OPACITY "WEBTOON_PANEL_OPACITY"
// webtoon: whether the floating panel fades out when it loses the focus
#define WEBTOON_PANEL_FADE "WEBTOON_PANEL_FADE"
// webtoon: where the floating dialogue panel was left by the reader
#define WEBTOON_TEXT_PANEL_POS "WEBTOON_TEXT_PANEL_POS"
// webtoon: the same place as a fraction of the reader, so a larger or smaller
// window keeps the note where the reader put it. (-1, -1) is the page-gap rule;
// this key replaces WEBTOON_TEXT_PANEL_POS, which is only read once to migrate.
#define WEBTOON_TEXT_PANEL_POS_FRACTION "WEBTOON_TEXT_PANEL_POS_FRACTION"
// webtoon: where the cut data of a comic is kept: in the database of its
// library, in a file next to the comic, or in both. The file travels with the
// book, so it is the default and the database is off; a comic opened on its own
// has no database to go to and always uses the file.
#define WEBTOON_DATA_DATABASE "WEBTOON_DATA_DATABASE"
#define WEBTOON_DATA_SIDECAR "WEBTOON_DATA_SIDECAR"
// webtoon: whether the measurement itself travels inside the cut file, base64
// in the same file. It is what makes a reopen instant and a book readable on
// another machine without measuring it again, at 6 to 15 MB per book.
#define WEBTOON_DATA_MEASUREMENT "WEBTOON_DATA_MEASUREMENT"
// webtoon: whether the walk over the rest of the book (every seam and every
// page's content) waits while the reader works. The page on screen and its
// neighbours are still measured; only the book-wide sweep stops, and it resumes
// where it stopped.
#define WEBTOON_SWEEP_PAUSED "WEBTOON_SWEEP_PAUSED"
// webtoon: whether a run is cut again from its first page when a seam turns out
// to join two files after pages of it were already shown. Off keeps every page
// the reader has seen, at the price of a page that ends where the drawing does
// not.
#define WEBTOON_RECUT_ON_SEAM "WEBTOON_RECUT_ON_SEAM"
#define CONTINUOUS_SCROLL "CONTINUOUS_SCROLL"
#define COVER_IS_SP "COVER_IS_SP"
#define BACKGROUND_COLOR "BACKGROUND_COLOR_10"
#define SHOW_TOOLBARS "SHOW_TOOLBARS"
#define BRIGHTNESS "BRIGHTNESS"
#define CONTRAST "CONTRAST"
#define GAMMA "GAMMA"
#define SHOW_INFO "SHOW_INFO"
#define SHOW_TIME_IN_INFO "SHOW_TIME_IN_INFO"
#define QUICK_NAVI_MODE "QUICK_NAVI_MODE"
#define DISABLE_MOUSE_OVER_GOTO_FLOW "DISABLE_MOUSE_OVER_GOTO_FLOW"
#define USE_SOFTWARE_GO_TO_FLOW "USE_SOFTWARE_GO_TO_FLOW"
#define ENLARGE_IMAGES "ENLARGE_IMAGES"
#define DO_NOT_TURN_PAGE_ON_SCROLL "DO_NOT_TURN_PAGE_ON_SCROLL"
#define USE_SINGLE_SCROLL_STEP_TO_TURN_PAGE "USE_SINGLE_SCROLL_STEP_TO_TURN_PAGE"
#define DISABLE_SCROLL_ANIMATION "DISABLE_SCROLL_ANIMATION"
#define MOUSE_MODE "MOUSE_MODE"
#define ESCAPE_KEY_BEHAVIOR "ESCAPE_KEY_BEHAVIOR"
#define SCALING_METHOD "SCALING_METHOD"
#define SAVE_RENDERED_PAGE_DIRECTORY "SAVE_RENDERED_PAGE_DIRECTORY"
#define EXTRACT_PAGE_DIRECTORY "EXTRACT_PAGE_DIRECTORY"

#define FLOW_TYPE_GL "FLOW_TYPE_GL"
#define Y_POSITION "Y_POSITION"
#define COVER_DISTANCE "COVER_DISTANCE"
#define CENTRAL_DISTANCE "CENTRAL_DISTANCE"
#define Z_COVER_OFFSET "Z_COVER_OFFSET"
#define COVER_ROTATION "COVER_ROTATION"
#define FADE_OUT_DIST "FADE_OUT_DIST"
#define LIGHT_STRENGTH "LIGHT_STRENGTH"
#define MAX_ANGLE "MAX_ANGLE"
#define PERFORMANCE "PERFORMANCE"
#define USE_OPEN_GL "USE_OPEN_GL"
#define X_ROTATION "X_ROTATION"
#define Y_COVER_OFFSET "Y_COVER_OFFSET"
#define V_SYNC "V_SYNC"
#define SERVER_ON "SERVER_ON"

#define MAIN_WINDOW_GEOMETRY "MAIN_WINDOW_GEOMETRY"
#define MAIN_WINDOW_STATE "MAIN_WINDOW_STATE"
#define COMICS_VIEW_HEADERS "COMICS_VIEW_HEADERS_9.16.3" // VALUE CHANGED IN 9.16.3 to avoid issues with previous versions
#define COMICS_VIEW_HEADERS_GEOMETRY "COMICS_VIEW_HEADERS_GEOMETRY"
#define COMICS_VIEW_STATUS "COMICS_VIEW_STATUS"
#define COMICS_VIEW_FLOW_SPLITTER_STATUS "COMICS_VIEW_FLOW_SPLITTER_STATUS"
#define SIDEBAR_SPLITTER_STATUS "SIDEBAR_SPLITTER_STATUS"
#define COMICS_GRID_COVER_SIZES "COMICS_GRID_COVER_SIZES"
#define COMICS_GRID_SHOW_INFO "COMICS_GRID_SHOW_INFO"
#define COMICS_GRID_INFO_WIDTH "COMICS_GRID_INFO_WIDTH"
#define COMICS_GRID_MIX_FOLDERS_AND_COMICS "COMICS_GRID_MIX_FOLDERS_AND_COMICS"
#define COMICS_GRID_START_COMICS_ON_NEW_ROW "COMICS_GRID_START_COMICS_ON_NEW_ROW"

#define COMIC_VINE_API_KEY "COMIC_VINE_API_KEY"
#define COMIC_VINE_BASE_URL "COMIC_VINE_BASE_URL"
#define COMIC_VINE_USER_AGENT "COMIC_VINE_USER_AGENT"

#define USE_BACKGROUND_IMAGE_IN_GRID_VIEW "USE_BACKGROUND_IMAGE_IN_GRID_VIEW"
#define OPACITY_BACKGROUND_IMAGE_IN_GRID_VIEW "OPACITY_BACKGROUND_IMAGE_IN_GRID_VIEW"
#define BLUR_RADIUS_BACKGROUND_IMAGE_IN_GRID_VIEW "BLUR_RADIUS_BACKGROUND_IMAGE_IN_GRID_VIEW"
#define USE_SELECTED_COMIC_COVER_AS_BACKGROUND_IMAGE_IN_GRID_VIEW "USE_SELECTED_COMIC_COVER_AS_BACKGROUND_IMAGE_IN_GRID_VIEW"
#define DISPLAY_GLOBAL_CONTINUE_READING_IN_GRID_VIEW "DISPLAY_GLOBAL_CONTINUE_READING_IN_GRID_VIEW"
#define DISPLAY_CONTINUE_READING_IN_GRID_VIEW "DISPLAY_CONTINUE_READING_IN_GRID_VIEW"
#define DISPLAY_RECENTLY_INDICATOR "DISPLAY_RECENTLY_INDICATOR"
#define NUM_DAYS_TO_CONSIDER_RECENT "NUM_DAYS_TO_CONSIDER_RECENT"
#define THIRD_PARTY_READER_COMMAND "THIRD_PARTY_READER_COMMAND"

// paging: the paged lists of the library window - the all-libraries list and the reading
// history - share one page size, so a page holds the same number of comics wherever the user
// pages. LIBRARY_PAGE_SIZE replaced UNIFIED_PAGE_SIZE and HISTORY_PAGE_SIZE, which are still
// read once so a value saved by an older version is not lost.
#define LIBRARY_PAGE_SIZE "LIBRARY_PAGE_SIZE"
#define UNIFIED_PAGE_SIZE "UNIFIED_PAGE_SIZE"
#define HISTORY_PAGE_SIZE "HISTORY_PAGE_SIZE"

// unified-library: force the all-libraries list with every library at startup. Without it the
// window comes back to the mode and the scope it was left on (FOLDER_PANEL_MODE,
// LIBRARY_SCOPE_PATH).
#define UNIFIED_MODE_ON_STARTUP "UNIFIED_MODE_ON_STARTUP"

// history: the reading history is capped, so that the list stays a history and not the whole
// library: ten pages of a page size rows by default.
#define HISTORY_MAX_PAGES "HISTORY_MAX_PAGES"
// history: the side the panel of what was read comes from, left or right
#define HISTORY_PANEL_SIDE "HISTORY_PANEL_SIDE"

// folder panel: what the panel next to the content lists shows. The user picks it with the
// button at the left of its title bar, and the choice is remembered.
#define FOLDER_PANEL_MODE "FOLDER_PANEL_MODE"

// folder panel: the library the window was scoped to when it was closed, by path, empty for
// every library. Restored with FOLDER_PANEL_MODE, so the window comes back to the entry of
// the sidebar it was left on, in the list or in a folder.
#define LIBRARY_SCOPE_PATH "LIBRARY_SCOPE_PATH"

// The window was left on the Trash entry, which has no path of its own.
#define LIBRARY_SCOPE_TRASH "LIBRARY_SCOPE_TRASH"
// The key 10.7.0 wrote. It is read once so a window left on the page comes back to it, and
// never written again.
#define LIBRARY_SCOPE_TRASH_LEGACY "LIBRARY_SCOPE_DELETED"

namespace YACReader {

static constexpr int PageSizeDefault = 500;
static constexpr int PageSizeMin = 50;
static constexpr int PageSizeMax = 5000;

// history: the page the reader's history panel asks for, which is also how many rows it
// requests from the library. The library pages its own history with PageSizeDefault.
static constexpr int HistoryPageSizeDefault = HistoryPageRows;
static constexpr int HistoryMaxPagesDefault = 10;
static constexpr int HistoryMaxPagesMin = 1;
static constexpr int HistoryMaxPagesMax = 100;

// history: the panel of what was read, on one side of the page
enum HistoryPanelSide {
    HistoryPanelOnTheLeft = 0,
    HistoryPanelOnTheRight = 1
};

// folder panel: the three ways the panel can list where the comics are. A library is a root
// folder in the two all-libraries modes, and the path tree is the tree of one library.
enum class FolderPanelMode {
    PathTree = 0,
    AllDirectories = 1,
    AllItems = 2
};

static const QString YACReaderLibrarComiscSelectionMimeDataFormat = "application/yacreaderlibrary-comics-ids";
// a row of the lists sidebar: its type (ReadingListModel::TypeList) and its id
static const QString YACReaderLibraryListRowMimeDataFormat = "application/yacreaderlibrary-list-row";
// the dragged rows of the comics view, in order (ComicRowId)
static const QString YACReaderLibraryComicRowsMimeDataFormat = "application/yacreaderlibrary-comic-rows";

enum FlowType {
    CoverFlowLike = 0,
    Strip,
    StripOverlapped,
    Modern,
    Roulette,
    Custom
};

enum ComicsViewStatus {
    Flow,
    Grid,
    Info
};

enum LibraryUITheme {
    Light,
    Dark
};

void addSperator(QWidget *w);
QAction *createSeparator();
QIcon noHighlightedIcon(const QString &path);
void colorize(QImage &img, const QColor &col);
QList<qulonglong> mimeDataToComicsIds(const QMimeData *data);
QList<ComicRowId> mimeDataToRows(const QMimeData *data);
void setRowsMimeData(QMimeData *data, const QList<ComicRowId> &rows);
QAction *wrappedToolbarAction(QAction *action);
QPixmap hdpiPixmap(const QString &file, QSize size);
QString imageFileLoader(QWidget *parent);
QString imagePathFromMimeData(const QMimeData *mimeData);
}
#endif
