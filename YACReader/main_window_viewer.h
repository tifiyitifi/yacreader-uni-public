#ifndef __MAIN_WINDOW_VIEWER_H
#define __MAIN_WINDOW_VIEWER_H
#include "themable.h"
#include "yacreader_global.h"

#include <QAction>
#include <QCloseEvent>
#include <QHash>
#include <QList>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPair>
#include <QPointer>
#include <QScrollArea>
#include <QSettings>
#include <QStringList>
#include <QToolBar>
#include <QToolButton>

#include <functional>
#include <optional>

#ifdef Y_MAC_UI
#include "yacreader_macosx_toolbar.h"
#endif

#include "comic_db.h"
#include "compare/compare_session.h"
#include "compare/dupl/dupl_analyzer.h"
#include "compare/dupl/dupl_difference.h"
#include "compare/dupl/dupl_export_settings.h"
#include "compare/dupl/dupl_session.h"
#include "shortcuts_manager.h"
#include "webtoon/webtoon_menu_context.h"
#include "webtoon/webtoon_position.h"
#include "webtoon/webtoon_state.h"

class Comic;
class Viewer;
class OptionsDialog;
class HelpAboutDialog;
class HttpVersionChecker;
class ShortcutsDialog;
class YACReaderSliderAction;
class YACReaderSlider;
class EditShortcutsDialog;
class HistoryPanel;
class WebtoonSourceMap;
class QTimer;
class QSplitter;
class QLabel;
class QMenu;

namespace YACReader {
namespace PageEdit {
class PairCompareWindow;
}
}

namespace Ocr {
class Controller;
class ModelManagerDialog;
class Panel;
class Service;
class SaveConfirmDialog;
}

namespace YACReader {
namespace PageEdit {
class CutFlowPanel;
class CutSegmentPanel;
class PreviewCutPanel;
class PreviewRuleDialog;
enum class CutRule;
enum class WriteResult;
struct WriteRequest;
struct WriteOutcome;
struct SliceWriteRequest;
}
}

// The window tests, so they can reach the pane states that need a dialog to produce.
class MainWindowViewerTest;

namespace YACReader {

namespace Compare {
class CompareController;
class CompareFrameOverlay;
class ComparePaneOverlay;
class CompareToolsPanel;
namespace Dupl {
class Analyzer;
class Overlay;
class PanelSection;
class ResultsView;
class MergePreviewModel;
class MergePreviewView;
enum class MarkAction;
}
}

class MainWindowViewer : public QMainWindow, protected Themable
{
    Q_OBJECT

public slots:
    void open();
    void open(QString path, ComicDB &comic, QList<ComicDB> &siblings);
    // page-ops: writes the orientation of the pane's book where it belongs.
    void savePageTransformsFor(Viewer *pane);
    void open(QString path, qint64 comicId, qint64 libraryId, YACReader::OpenComicSource source);
    void openFolder();
    void openRecent();
    void openLatestComic();
    void openComicFromRecentAction(QAction *action);
    void saveImage();
    void extractPages();
    void toggleToolBars();
    void hideToolBars();
    void showToolBars();
    void enableActions();
    void disableActions();
    void disablePreviousNextComicActions();
    void toggleFullScreen();
    void toFullScreen();
    void toNormal();
    void loadConfiguration();
    void newVersion();
    void openPreviousComic();
    void openNextComic();
    void openLeftComic();
    void openRightComic();
    // The same comic the reader would move to, but in a window of its own: the comic on
    // screen stays where it is.
    void openPreviousComicInNewWindow();
    void openNextComicInNewWindow();
    // A random comic of the list the reader is following, here or in another window.
    void openRandomComic();
    void openRandomComicInNewWindow();
    void openComicFromPath(QString pathFile);
    void openSiblingComic(QString pathFile);
    // `atPage` is the page to open on, -1 for the first one.
    void openComic(QString pathFile, int atPage = -1, bool libraryComic = false);
    // Show the comic file selected in its folder, and delete it with the library when it
    // is open from a library.
    void openContainingFolder();
    // locate-in-library: ask YACReader Library to show this comic in its folder, select it
    // and sweep the blue frame over it. Only a comic opened from a library has a folder.
    void locateInLibrary();
    void deleteCurrentComic();
    void permanentlyDeleteCurrentComic();
    void openFolderFromPath(QString pathDir, int atPage = -1);
    void openFolderFromPath(QString pathFile, QString atFileName);
    void adjustToFullSizeSwitch();
    void fitToPageSwitch();
    void resetZoomLevel();
    void increasePageZoomLevel();
    void decreasePageZoomLevel();
    void reloadOptions();
    // Restarts the viewer, keeping the comic and the order it was opened with.
    void restartApplication();
    void updateContextMenuPolicy();
    void fitToWidth();
    void fitToHeight();
    void toggleWidthHeight();
    void checkNewVersion();
    void processReset();
    void startOcrCapture();
    void closeOcrPanel();
    // page-edit: cut mode (see Viewer::setMarkMode), its two point keys and the
    // page key. `Ctrl+Delete` only marks while the mode is on; outside it the
    // whole comic deletion keys keep their meaning.
    void toggleMarkMode();
    void markInPoint();
    void markOutPoint();
    // page-edit: the plan's history. The window owns the actions and turns a
    // step index into the message the reader sees.
    void undoCutPlan();
    void redoCutPlan();
    void jumpToCutPlanStep(int index);
    void markCurrentPage();
    // page-edit: the segment list's keys. PageUp / PageDown walk the list, and
    // the two Shift keys jump to the ends of the segment the page is on.
    void goToPreviousCutSegment();
    void goToNextCutSegment();
    void jumpToCutSegmentStart();
    void jumpToCutSegmentEnd();
    void goToCutSegment(int direction);
    // page-edit: the preview filter and its floating panel.
    void togglePreviewCut(bool enabled);
    void updatePreviewCutState();
    void updatePreviewPanel();
    void updateCutFlowPlan();
    // The sliced rail needs the pictures the reader sees, not archive entries:
    // compose a window around the page on screen and hand it to the rail.
    void feedCutRailThumbnails();
    // page-edit: the segment list on the right, fed from the same plan. It is
    // also what the segment keys walk.
    void updateCutSegmentPanel();
    // page-edit: the rule row above the segment list. It is refreshed on its
    // own when the rule changes, because updateCutSegmentPanel() rebuilds the
    // list and would drop the rows chosen for a batch removal.
    void updateCutSegmentRule();
    // page-edit: the width of the segment list. Saved when the handle is let go
    // and when the mode ends, restored when it starts.
    void saveCutSegmentWidth();
    void restoreCutSegmentWidth();
    void showCutFlow(bool visible);
    void openSaveEditedCopy(YACReader::PageEdit::CutRule rule);
    // The one handler behind Ctrl+S: saves whatever the mode on screen works on.
    void saveCurrentContext();

private:
    // page-edit: the book a copy is being made from, captured when the save is
    // asked for. The write runs on a worker, so the reader may turn to another
    // comic before it finishes; what happens to the original and where the copy
    // is recorded must still name the book that was cut, not the one on screen
    // when the write lands. Only a reference is needed here; the state itself is
    // defined further down. It stays out of the slots block, which moc parses as
    // signal and slot declarations only.
    struct PaneState;

public slots:
    // page-edit: asks for the name and the rule, then writes the copy.
    void saveEditedCopy();
    // page-edit: writes the copy on a worker thread, with a progress dialog that
    // can stop it. `finishEditedCopy` reports the result when it is done.
    void startEditedCopyWrite(const YACReader::PageEdit::WriteRequest &request,
                              const QString &outputPath,
                              int totalPages,
                              int mappedPage,
                              int sourcePage,
                              int afterSaveChoice,
                              int rule,
                              const PaneState &source,
                              bool inheritMetadata,
                              bool inheritLists);
    // The sliced-page writer, with the same progress/cancel/report shell.
    void startSlicedCopyWrite(const YACReader::PageEdit::SliceWriteRequest &request,
                              const QString &outputPath,
                              int totalPages,
                              int mappedPage,
                              int sourcePage,
                              int afterSaveChoice,
                              const PaneState &source,
                              bool inheritMetadata,
                              bool inheritLists);
    // Shows the result, then does the "after saving" choice when the reader did
    // not pick an action in the dialog. `sourcePage` is where the original was
    // when the save was asked for, so the comparison opens there and not on
    // whatever page the reader has moved to since.
    void finishEditedCopy(const YACReader::PageEdit::WriteOutcome &outcome,
                          const PaneState &source,
                          const QString &outputPath,
                          int totalPages,
                          int mappedPage,
                          int sourcePage,
                          int afterSaveChoice,
                          int rule,
                          bool inheritMetadata,
                          bool inheritLists,
                          bool slicedPages = false);
    // The enabled state and the tooltip of saveAction, from the current mode.
    void updateSaveActionState();
    // The keys the webtoon panel prints under its tools, by button object name.
    // Built from the actions, never from the settings file, so a rebind that has
    // not been written back yet is already shown.
    QHash<QString, QString> webtoonKeyHints() const;
    // Pushes webtoonKeyHints() to both panes: the right one of a comparison is
    // built once and kept, so a rebind made while it is hidden must not leave it
    // stale.
    void pushWebtoonKeys();
    // Borrows I/O/Up/Down/Delete/comic-delete from the reader while cut mode is
    // on, and gives them back when it ends.
    void syncCutModeKeys();
    // page-edit: the split key lives with the Split tile, so its enabled state
    // follows the same gate and has to be refreshed whenever the page moves.
    void updateCutSplitActionState();
    // page-edit: tells the library that owns the folder about a new file, and
    // returns the one line the result dialog shows about it.
    QString registerEditedCopy(const QString &path, const PaneState &source,
                               bool inheritMetadata, bool inheritLists);
    // page-edit: the window that walks a book against a copy saved from it. One
    // instance, retargeted when another comparison is asked for.
    void openPairCompareWindow(const QString &leftPath, const QString &rightPath, int leftPage);
    // page-edit: the window the library's "Compare cut copies" entry opens. Same
    // window; the name says the two files are a book and one of its copies.
    void openCutCompareWindow(const QString &leftPath, const QString &rightPath, int page);
    // page-edit: the "move the original to the trash" choice: lets go of the
    // original, deletes it the way the reader deletes a comic, and opens the copy.
    // `original` is the pane as the save started, not the comic on screen now.
    void deleteEditedOriginal(const PaneState &original, const QString &copyPath, int copyPage);
    // page-edit: the sentence shown when the copy could not be written.
    QString describeWriteFailure(YACReader::PageEdit::WriteResult result, const QString &detail) const;
    void openOcrModelManager();
    void setUpShortcutsManagement();
    void refreshPrevNextActions();
    // history: the playlist of what was read, beside the page or floating over it
    void toggleHistoryPanel();
    void openHistoryPanel();
    void closeHistoryPanel();

    void toggleFitToWidthSlider();

    // Escape key handling: either quits (default) or cancels the topmost active mode,
    // depending on the EscapeKeyBehavior setting.
    void onEscapePressed();

    // compare: dual-pane reading. Shift+V opens the two panes (the current comic on the left,
    // the next one of the list on the right) and, pressed again, gives the keyboard to the
    // other pane.
    void compareMarkCurrentComic();
    void toggleComparisonLink(bool linked);
    // Leaves the comparison and keeps the active comic.
    void exitComparison();
    // Swaps the two comics, each one keeping its page and its library.
    void swapCompareSides();
    // compare: opens the comic at `path` beside the one on screen. Used by the command line,
    // where the library launches the reader with the two comics of a comparison. `compareRoot`
    // is the root of the library the comic belongs to, because `path` alone does not say it.
    // `fromLibrary` marks the comparison as the library's own entry, which is what lets the
    // duplicate detection start by itself (see the panel settings).
    void compareWithPath(const QString &path, qint64 comicId = -1, quint64 libraryId = 0,
                         const QString &compareRoot = QString(), bool fromLibrary = false,
                         int rightPage = -1);
    // compare: the floating tools of the comparison have their own visibility, independent
    // from the main toolbar. Only meaningful while the two panes are open.
    void toggleCompareTools(bool shown);

public:
    // The step a left/right key moves through the list: the key on the left reaches the
    // previous comic and the one on the right the next, unless the comic is read right to
    // left (manga mode), where the order runs the other way. openLeftComic/openRightComic
    // and the two keys that open a new window all read it, and the tests pin the rule.
    static int comicStepForKey(bool leftKey, bool mangaMode);

    // The menu of a right click on a toolbar. QMainWindow builds it from the toolbars, and
    // the floating tools of the comparison are not one, so they are added here by hand.
    QMenu *createPopupMenu() override;

    /*void viewComic();
                void prev();
                void next();
                void updatePage();*/

private:
    //! State
    bool fullscreen;
    bool toolbars;
    bool fromMaximized;
    QByteArray geometryBeforeFullScreen;

    QString currentDirectory;
    QString currentComicPath;
    // webtoon: the comic whose "saved next to the file" note was already shown, so
    // a comic opened on its own says it once and not on every mark.
    QString webtoonSidecarToldPath;
    // webtoon: the comic whose cut file could not be written, so a read-only folder
    // is reported once instead of on every mark.
    QString webtoonSidecarFailedPath;
    // webtoon: one store is waiting for the burst of measurements to settle. The
    // file is small while the cut table is not written, so a short debounce keeps
    // a sweep from rewriting it once per page.
    QTimer *webtoonStateStoreTimer = nullptr;
    QTimer *webtoonPositionStoreTimer = nullptr;
    // webtoon: whether the open book has a row in `webtoon_position`. A page
    // manga has none, so its page turns must not open the library database to
    // delete a row that was never there.
    bool webtoonPositionStored = false;
    // The comic and the revision of the last snapshot written: a page turn or a
    // panel refresh recomputes nothing new, and the table of a finished book can
    // be several megabytes.
    QString webtoonStateStoredPath;
    quint64 webtoonStateStoredRevision = 0;
    //! Widgets
    Viewer *viewer;
    // compare: the two panes live in this splitter, which sits inside the history splitter.
    // Both exist from the start, so they cannot drift apart; the right one is hidden until a
    // comparison shows it.
    QSplitter *compareSplitter = nullptr;
    Viewer *compareRightViewer = nullptr;
    Compare::CompareController *compareController = nullptr;
    Compare::CompareToolsPanel *compareTools = nullptr;
    Compare::ComparePaneOverlay *compareLeftOverlay = nullptr;
    Compare::ComparePaneOverlay *compareRightOverlay = nullptr;
    // compare: one frame over the pair, red around both pages of the same file and blue
    // around the page of the pane with the keyboard. It belongs to the window because the
    // same-comic frame crosses the divider.
    Compare::CompareFrameOverlay *compareFrameOverlay = nullptr;
    // compare: one title over the divider, when both panes show the same file. The pane
    // overlays cannot draw outside their pane, so this one belongs to the window.
    QLabel *compareSharedTitle = nullptr;
    QString compareSharedTitleText;
    QAction *compareMarkAction = nullptr;
    QAction *compareLinkAction = nullptr;
    QAction *compareSwapAction = nullptr;
    QAction *compareExitAction = nullptr;
    QAction *showCompareToolsAction = nullptr;
    // The choice made with `showCompareToolsAction` outlives one comparison and is kept for
    // the life of the window: the tools do not reopen or stay hidden against the last choice.
    bool compareToolsWanted = true;
    // Which of the two compare actions the keys run. The keys stay the user's; this only says
    // what pressing them does, and it is kept in the same settings file as the shortcuts.
    CompareKeysLayout compareKeysLayout = CompareKeysLayout::ToggleAndSwitch;
    // Deleting a comic while comparing can leave the two panes and keep the comic that is
    // left instead of leaving an empty pane behind. The reader's choice, off by default.
    bool compareLeaveOnDelete = false;

    // compare-dupl: the duplicate page detection of the comparison. The analyzer decodes a
    // snapshot of both books on a worker thread and reports the pairs; the overlays draw the
    // red boxes of the pair on screen. A change of the window or of a page only redraws them,
    // it does not run the analysis again.
    Compare::Dupl::Analyzer *duplAnalyzer = nullptr;
    Compare::Dupl::Overlay *duplLeftOverlay = nullptr;
    Compare::Dupl::Overlay *duplRightOverlay = nullptr;
    Compare::Dupl::Settings duplSettings;
    Compare::Dupl::AnalysisResult duplResult;
    // A comparison that comes from the library analyses itself when both panes have their
    // comic, and stops at the first pair it found. The choice is the panel settings', the
    // default is on, and it only applies to that entry: Shift+P stays as it is.
    bool duplAutoAnalyseFromLibrary = true;
    // Read by the comparison that is opening now, and dropped when it is left.
    bool compareFromLibrary = false;
    bool duplLibraryAutoPending = false;
    // Set while the library's own run is in flight, so its `finished` is the one that moves
    // the panes. A run the user starts by hand never moves them.
    bool duplLibraryAutoJump = false;
    // The page each pane showed when the library's run started, and the page each book was
    // last read at, in book pages. The first pair is only shown if the panes did not move in
    // the meantime; the own page returns to the second pair of numbers.
    int duplLibraryStartLeft = -1;
    int duplLibraryStartRight = -1;
    int duplLibraryOwnPageA = -1;
    int duplLibraryOwnPageB = -1;
    // The differences of the pair on screen, kept while the two pages and the settings are
    // the same: scrolling, zooming and the panel itself only repaint the boxes.
    Compare::Dupl::Difference duplDifference;
    qint64 duplDifferenceLeftKey = 0;
    qint64 duplDifferenceRightKey = 0;
    int duplDifferenceSensitivity = -1;
    int duplDifferenceMaxBoxes = -1;
    bool duplDifferenceValid = false;
    // compare-dupl: everything the detection remembers, keyed by book: the pairs, the groups
    // they form, the pages the user marked and the page the user is at. Swapping the panes
    // only changes which side shows which book; changing a comic clears it.
    Compare::Dupl::Session duplSession;
    // The pair the results list moved the panes to, in book pages: a page turn that leaves it
    // ends the browsing and makes the current pages the user's own again.
    int duplBrowsedPageA = -1;
    int duplBrowsedPageB = -1;
    // A pair sets the two panes one at a time: the check that the user left it waits for the
    // event loop, and this keeps it from being queued twice.
    bool duplBrowseCheckQueued = false;
    // True while the window reloads the panes for a swap: the pair of books is the same, so
    // the result, the marks and the own page survive the reload.
    bool duplKeepResult = false;
    // What the strip was built from: the session revision and the side of book A. A page turn
    // changes neither, so the list is not rebuilt for nothing.
    int duplPanelRevision = -1;
    bool duplPanelLeftIsA = true;
    // Both panes show the same file: the analysis is refused, there is nothing to pair.
    bool duplSameBook = false;
    // compare-dupl: the run and the section of the side panel.
    QAction *compareDuplAnalyzeAction = nullptr;
    Compare::Dupl::PanelSection *duplPanelSection = nullptr;
    // The comparison is three columns: a slot, the pages, a slot. The side panel of the
    // detection is moved into one of the two slots, never rebuilt, so it keeps its values.
    QSplitter *comparisonSplitter = nullptr;
    QWidget *duplPanelSlotLeft = nullptr;
    QWidget *duplPanelSlotRight = nullptr;
    QWidget *duplDock = nullptr;
    bool duplDockPlacePending = false;
    // The results table lives in the side panel now, not under the pages.
    Compare::Dupl::ResultsView *duplResultsView = nullptr;
    // The merge preview of the export: one shared model with the side-panel tab and the export
    // dialog. It edits the marks and the explicit page order of the current comparison.
    Compare::Dupl::MergePreviewModel *duplMergePreviewModel = nullptr;
    Compare::Dupl::MergePreviewView *duplMergePreviewView = nullptr;
    // The mark keys of AntiDupl: `1` / `2` / `3` delete a page or the pair, `4` / `5` / `6`
    // keep a page or the pair, and `7` / `8` / `9` keep the whole left, right or both books.
    // They are fixed keys of the panel, not user shortcuts.
    QAction *duplMarkLeftKeyAction = nullptr;
    QAction *duplMarkRightKeyAction = nullptr;
    QAction *duplMarkBothKeyAction = nullptr;
    QAction *duplMarkSaveLeftKeyAction = nullptr;
    QAction *duplMarkSaveRightKeyAction = nullptr;
    QAction *duplMarkSaveBothKeyAction = nullptr;
    QAction *duplMarkSaveWholeLeftKeyAction = nullptr;
    QAction *duplMarkSaveWholeRightKeyAction = nullptr;
    QAction *duplMarkSaveWholeBothKeyAction = nullptr;
    // Up/Down belong to the page until the panel has groups to walk. Keeping the two actions
    // here is what lets the window take the keys away from the page and give them back.
    QAction *duplPreviousGroupAction = nullptr;
    QAction *duplNextGroupAction = nullptr;
    QAction *moveUpAction = nullptr;
    QAction *moveDownAction = nullptr;

    // compare-dupl: one step of the mark history. A step records the state of every page it
    // changed before and after, so one undo restores a single click, a pair click or a whole -
    // book click exactly, including the deletion/save choice.
    struct MarkChange {
        Compare::Dupl::PageRef page;
        bool wasDeleted = false;
        bool wasSaved = false;
        bool deleted = false;
        bool saved = false;
    };
    struct MarkCommand {
        QVector<MarkChange> changes;
        // A row move records the order before and after, so undo restores the exact sequence
        // in the same history as the page marks.
        bool orderChanged = false;
        QVector<Compare::Dupl::PageRef> orderBefore;
        QVector<Compare::Dupl::PageRef> orderAfter;
    };
    QVector<MarkCommand> duplUndo;
    QVector<MarkCommand> duplRedo;
    // The export settings of the last accepted export dialog. Loaded with the other reader
    // settings and written back whenever the dialog is accepted.
    Compare::Dupl::ExportPreferences duplExportPreferences;

    // compare: everything one pane needs to behave like a normal reader. The left pane keeps
    // its state in the window's own fields; this type is how either pane is captured, carried
    // around (swap, navigation) and loaded back.
    struct PaneState {
        QString path;
        ComicDB comic;
        QList<ComicDB> siblings;
        QStringList roots;
        QList<quint64> libraryIds;
        qint32 siblingIndex = -1;
        quint64 libraryId = 0;
        bool isClient = false;
        // Value-initialised: OpenComicSource has no default member initialisers.
        OpenComicSource source { OpenComicSource::Folder, 0 };
        QString previousComicPath;
        QString nextComicPath;
        QString directory;
        int page = 0;
        bool valid() const { return !path.isEmpty(); }
    };
    // The right pane's storage; the left pane lives in the window's own fields above.
    PaneState compareRight;
    Compare::CompareMode compareMode = Compare::CompareMode::Off;
    // Set while the window itself reloads a pane, so the open() paths do not mistake it for
    // the user opening another comic and tear the comparison down.
    bool adjustingCompare = false;

    bool isComparing() const;

    // compare: the only place where the two panes are not symmetric. snapshotPane(Left) reads
    // the window's fields, loadPane(Left) writes them; the right pane is a plain member.
    PaneState snapshotPane(Compare::Side side) const;
    void loadPane(Compare::Side side, const PaneState &pane);

    // compare: the pane the pane-scoped actions work on: the one that has the keyboard while
    // the comparison is open, the window's own reader the rest of the time.
    struct ActivePane {
        Compare::Side side = Compare::Side::Left;
        Viewer *viewer = nullptr;
        Compare::ComparePaneOverlay *overlay = nullptr;
        QString path;
    };
    ActivePane activePane() const;
    // compare: keeps the pane-scoped actions and the bookmark switch in step with the pane
    // that has the keyboard. A no-op outside the comparison.
    void syncPaneActionState();
    // only the Trash page has a permanent deletion: the action is hidden outside
    // of it and follows the active pane while comparing
    void updatePermanentDeleteAction();
    // webtoon: the rotation check mark and the enabled state follow the page on
    // screen, which can change without the action being triggered.
    void updateRotatePageAction();
    // webtoon: the cut data of `path`, from the file next to it when that is where
    // new data goes, otherwise from the library record, with the other one as a
    // fallback. An empty state means "nothing stored", not "no webtoon".
    Webtoon::State storedWebtoonState(const QString &path, qint64 comicInfoId);
    // webtoon: the exact slice kept in the library position table (W135), or an
    // invalid position when none was stored.
    Webtoon::ReadingPosition storedWebtoonPosition(const QString &path, qint64 comicInfoId, bool *stored = nullptr);
    void storeWebtoonPosition(const QString &path, qint64 comicInfoId, Viewer *pane);
    void scheduleWebtoonPositionStore();
    // webtoon: writes the cut data of the open book where the settings say, and
    // returns the file it wrote (empty when it wrote none). A comic opened on its
    // own has no library record, so its data always goes next to the file. Unless
    // `force` is set, a store whose revision was already written is skipped: a page
    // turn does not rewrite the table of a finished book.
    QString storeWebtoonState(const QString &path, qint64 comicInfoId, Viewer *pane, bool force = false);
    // webtoon: writes the state a re-measure starts from (the reader's layer, no
    // measurement) to the same stores, before the analysis restarts (0036).
    QString storeWebtoonRescanState(const QString &path, qint64 comicInfoId, Viewer *pane);
    // webtoon: writes the cut data of a book that was measured before the file
    // next to it existed, when the book is opened. An existing file is left alone:
    // it is the record of the book, not of this run.
    void ensureWebtoonCutData(const QString &path, qint64 comicInfoId, Viewer *pane);
    // webtoon: stores the cut data once for a burst of changes. The state signal and
    // the table signal both fire when a book completes, and with the measurement
    // inside the file that would be two writes of up to 15 MB.
    void scheduleWebtoonStateStore();
    // Moves the keyboard focus to the next/previous tool button of the toolbar.
    void moveToolBarFocus(int step);
    // The fit mode is one setting for the window: changing it has to redraw both panes, not
    // only the one that holds the keyboard.
    void refreshPaneScales();
    // The manual cut's whole page owns a fit of its own: W / V / A change it and
    // nothing else. False when the active pane is not showing it.
    bool fitWebtoonDisplay(int fit);
    // Puts the fit actions back on the mode the reader will get when the whole
    // page is closed.
    void syncFitModeActions();
    Viewer *paneViewer(Compare::Side side) const;
    Compare::ComparePaneOverlay *paneOverlay(Compare::Side side) const;
    // compare: a pane that shows no comic is a legal state (the end of a list after a
    // deletion), not an error: it keeps its place, its overlay and the placeholder text.
    void emptyPane(Compare::Side side);

    // compare: the window itself is loading a pane. open() must not tear the comparison down
    // and reset() must not either, even though both normally mean "another comic".
    class ScopedPaneLoad
    {
    public:
        explicit ScopedPaneLoad(MainWindowViewer *window)
            : window(window), previous(window->adjustingCompare)
        {
            window->adjustingCompare = true;
        }
        ~ScopedPaneLoad() { window->adjustingCompare = previous; }
        ScopedPaneLoad(const ScopedPaneLoad &) = delete;
        ScopedPaneLoad &operator=(const ScopedPaneLoad &) = delete;

    private:
        MainWindowViewer *window;
        bool previous;
    };

    PaneState paneStateForFile(const QString &path) const;
    PaneState paneStateFromSibling(const PaneState &from, qint32 index) const;
    // Asks the library for a comic and the list around it. Returns an invalid state when the
    // library cannot answer, so the caller can fall back to a plain file.
    PaneState paneStateFromComicId(quint64 libraryId, qint64 comicId, YACReader::OpenComicSource source, const QString &rootPath = QString());
    // compare: a random comic of the list the pane is following.
    PaneState randomPaneState(Compare::Side side);
    PaneState adjacentPaneState(const PaneState &from, int step) const;
    // the path of one entry of a pane's list
    QString panePathFor(const PaneState &pane, qint32 index) const;
    void storePanePage(Compare::Side side);
    // `startLinked` keeps the two panes on the same page from the start. The Shift+V entry
    // leaves it off, so the second comic can be changed before the link is turned on.
    void startComparison(const PaneState &left, const PaneState &right, bool startLinked = false);
    // compare: a deletion is an operation of one pane. The comic leaves both panes' lists,
    // the pane the user deleted from moves on in place, and the comparison stays open.
    void deletePaneComic(Compare::Side side, bool permanent);
    // Removes `removed` from one pane's list and returns the index it occupied, or -1.
    int removeComicFromPaneList(Compare::Side side, const PaneState &removed);
    // Opens the comic that took the deleted one's place in the list, or empties the pane.
    void loadAfterPaneDeletion(Compare::Side side, int removedIndex);
    // Gives the keyboard to the other pane of an open comparison.
    void switchCompareControl();
    void setCompareActiveSide(Compare::Side side);
    // compare: the pane a right click was opened on: its menu can give it the keys, whatever
    // the press itself did.
    void switchCompareControlFromPane(Viewer *pane);
    // The page menu belongs to the mode the reader is in. Reading keeps the
    // pane's whole list; every other mode shows the commands it needs at the
    // first level and keeps the rare ones in at most two flat submenus, `File`
    // and `More`. Nothing else is nested, and the group below is a classifier
    // for the reading list, not a second menu tree.
    enum class MenuGroup {
        File, // the book: open, save, extract, delete, the neighbouring comics
        Generic, // tools, window and help: no comic and no mode owns them
        Reading, // the page and the cut switches
        PagePlan, // the way into the page plan and its preview
        Plan, // the plan's marks
        WebtoonBook, // the webtoon modes
        WebtoonView, // the commands of the sliced strip on screen
        Compare, // the comparison's own commands
    };
    enum class PageMenuMode {
        Reading,
        CutMode,
        WebtoonBrowse,
        ManualCut,
        Compare,
        OcrCapture,
    };
    struct PageMenuState {
        bool loaded = false;
        bool webtoonBook = false;
        bool sliced = false;
        bool processing = false;
        bool manualCut = false;
        bool markMode = false;
        bool ocrMode = false;
        bool comparing = false;
    };
    PageMenuState pageMenuState(Viewer *pane) const;
    PageMenuMode pageMenuMode(const PageMenuState &state) const;
    MenuGroup menuGroupOf(QAction *action) const;
    bool readingMenuShows(MenuGroup group, const PageMenuState &state) const;
    // `context` is what the pointer is on when the manual cut's overlay asked
    // for the menu; null for a plain right click on the pane.
    QMenu *buildPaneContextMenu(Viewer *pane, const Webtoon::MenuContext *context = nullptr);
    // The modes. The first level is flat; only `addRareSubmenus()` nests, and it
    // is the one place the rare commands are kept: `File` for the book, `More`
    // for the tools, window, help block and the mode's own rare set.
    void addReadingEntries(QMenu *menu, Viewer *pane, const PageMenuState &state);
    void addCutModeEntries(QMenu *menu, Viewer *pane);
    void addWebtoonBrowseEntries(QMenu *menu, Viewer *pane);
    void addCompareEntries(QMenu *menu, Viewer *pane);
    void addOcrEntries(QMenu *menu, Viewer *pane);
    // The rare commands of a mode: `extra` first, then the generic pane actions.
    // `includeOcr` is off where the mode refuses capture; `includeFile` is off
    // where the mode keeps its file block in `More` instead of a `File` door.
    void addRareSubmenus(QMenu *menu, Viewer *pane, const QList<QAction *> &extra, bool includeOcr,
                         bool includeFile);
    // The manual cut's own commands. They have no QAction on the pane because
    // they act on the pane the menu was opened on, not on whichever pane has the
    // keyboard, and the session is the only state that offers them.
    void addSessionBlock(QMenu *menu, Viewer *pane, const Webtoon::MenuContext *context);
    void addManualCutContext(QMenu *menu, Viewer *pane, const Webtoon::MenuContext &context);
    // The two join verbs, flat, where `Cancel the join` sits in the pane's list.
    void addJoinVerbs(QMenu *menu, Viewer *pane);
    // compare: opens the previous (`step` -1) or next (`step` 1) comic of the controlled
    // pane's list in that pane. Only possible while the pages are unlinked.
    void changeCompareComic(int step);
    // compare: keeps Ctrl+Left/Right in step with the controlled pane and its list.
    void updateCompareNavigationActions();
    void openRightPane(const PaneState &pane);
    void openMainPane(const PaneState &pane);
    void leaveComparison(bool keepComic = false);
    // compare: a deletion left the comparison to be closed on the comic that is still there.
    // `deletedSide` names the pane the comic was deleted from; the other one is kept.
    void leaveComparisonAfterDeletion(Compare::Side deletedSide);
    void updateCompareTools();
    void updateCompareOverlays();
    // Puts the frame of the pair on screen: the union of the two visible pages when both
    // panes show the same file, the visible page of the active pane when they do not.
    void placeCompareFrames();
    // compare: the two actions of the comparison keep the keys the shortcut editor gives them;
    // this only changes what they do and what their tiles say, according to the key layout.
    void setCompareKeysLayout(CompareKeysLayout layout);
    void applyCompareKeyLayout();
    // compare-dupl: copies both books' encoded pages, runs the match in the background and
    // keeps the result. Refused while the two panes show the same file. `force` is the user
    // asking for a new run: without it a pair that was already analysed is not run again.
    void startDuplAnalysis(bool force = false);
    // compare-dupl: a comparison that comes from the library analyses itself once both panes
    // have their comic. It is silent: the panel has always shown the progress of a run. A pair
    // that was already analysed is not run again, it goes straight to its first pair.
    void beginLibraryDuplAnalysis();
    // compare-dupl: the panes move to the first pair of the run, linked, unless the user has
    // already turned a page since the comparison opened. The own page each side goes back to
    // is the page that comic was last read at, not the page the other one is showing.
    void jumpToFirstDuplPair();
    // The window saves the choice made in the panel settings:
    void setDuplAutoAnalyseFromLibrary(bool enabled);
    // compare-dupl: stops a run in flight and forgets its pairs. The window calls it before
    // it replaces or closes a pane, so a stale result never reaches the new pages.
    void cancelDuplAnalysis();
    // compare-dupl: draws the boxes of the pair on screen, or clears them when those two pages
    // are not a pair. Called on every page turn, pane change and reload.
    void updateDuplDifferences();
    // compare-dupl: keeps the section of the panel (pages, progress, pairs) and its run switch
    // in step with the window.
    void refreshDuplPanel();
    // compare-dupl: the session belongs to the pair of books on screen; these keep its books,
    // the own page, the rows of the strip and its file in step.
    void refreshDuplBooks();
    void refreshDuplOwnPages();
    void updateDuplPanelRows(bool force = false);
    // compare-dupl: the side panel and its results are only on screen while the comparison is.
    void showDuplResults(bool show);
    // The panel opens on the side it was left at, at the width it was left at.
    void placeDuplDock();
    void selectDuplResultRow(int row);
    // compare-dupl: the mark actions of the panel act on the row selected in the table. The
    // same button takes its mark back, so every action is a toggle; the history keeps the
    // changes reversible, and is dropped with the session they describe.
    void applyDuplMark(Compare::Dupl::MarkAction action);
    void undoDuplMark();
    void redoDuplMark();
    void applyDuplMarkCommand(const MarkCommand &command);
    void commitDuplMarkCommand(const MarkCommand &command);
    void clearDuplMarkHistory();
    void refreshDuplAfterMarks();
    // The shared export preview: refreshed after marks, books or pane swaps, and the entry
    // points for its order edits. Every move is one undo step.
    void refreshDuplMergePreview();
    void updateDuplPreviewOrderEditing();
    void moveDuplPreviewRow(int fromRow, int targetRow);
    void resetDuplPreviewOrder();
    // The target of a right-click on a pane: the book shown in that pane and its current page.
    // False when the pane is not one of the comparison panes or has no page to mark.
    bool duplPaneTarget(Viewer *pane, Compare::Dupl::Book &book, int &page) const;
    // The page and whole-book marks of a right-click or of one key press. Each call records
    // only the pages whose state changes in one undo step.
    void applyDuplPageMark(const Compare::Dupl::PageRef &page, bool keep);
    void applyDuplWholeBookMark(const QVector<Compare::Dupl::Book> &books, bool keep);
    bool duplBookFullySaved(Compare::Dupl::Book book) const;
    int duplKeptPageCount() const;
    // The pair the mark actions work on: the chosen row, or the pages on screen. False when
    // there is no pair to mark at all.
    bool duplMarkTarget(int &leftPage, int &rightPage) const;
    // The pressed state of the four mark tiles and the enabled state of the actions that only
    // make sense with a pair.
    void updateDuplMarkStates();
    // Up/Down walk the groups while the panel shows a result, and scroll the page otherwise.
    void updateDuplGroupShortcuts();
    void moveDuplGroup(int delta);
    // compare-dupl: exports the marked pages, either as one merged archive or as two separate
    // archives. The dialog is a thin layer over this, so an export can be checked without a
    // modal window. Files are staged, read back and renamed together; an existing file is
    // never overwritten and originals are only deleted after every archive succeeds.
    bool exportDuplComparison(const Compare::Dupl::ExportPreferences &preferences,
                              QStringList *files = nullptr, QString *error = nullptr);
    // The old single-archive entry point, kept for callers that only know the merge.
    bool mergeDuplComparison(QString *error = nullptr, QString *mergedFile = nullptr,
                             const QString &targetDirectory = QString());
    void showDuplExport();
    // Opens the folder of the merge export, selected when there is a file. Before a merge the
    // folder is the one the new comic would go to, which is not one answer when the two comics
    // live apart: the reader then asks which of the two folders to open.
    void showDuplExportLocation();
    // The originals of the last merge, through the reader's own deletion path (trash or the
    // library's policy), for the sides the merge dialog asked for. Called only after the merge
    // dialog asked about it.
    void deleteMergedOriginals(bool deleteLeft, bool deleteRight);
    // Set while deleteMergedOriginals() runs: the merge dialog already asked, so the reader's
    // own "delete this comic?" question must not be asked again.
    bool duplDeleteWithoutConfirmation = false;
    void saveDuplSession(bool evenWithoutResult = false) const;
    void loadDuplSession();
    // True when the left pane shows book A of the session (a swap turns this around).
    bool duplLeftIsBookA() const;
    // compare-dupl: a change made in the inline settings. Nothing is run: a detection
    // parameter only marks the pairs of the last run out of date, a highlight or list
    // parameter only redraws what that run found.
    void applyDuplSettings(const Compare::Dupl::Settings &values, bool needsReanalysis);
    // Puts the window-level title of a same-comic comparison over the two panes, and elides it
    // again when the splitter changes width.
    void placeCompareSharedTitle();
    void updateCompareActions();
    void sendCompareComic();
    void sendPaneComic(Compare::Side side);
    // The pane the page keys go to: the right one while it holds the control of the comparison.
    Viewer *activeViewer() const;

    // compare: the magnifier is a single instrument shared by both panes, so it opens,
    // moves, grows and closes on both of them.
    void toggleMagnifyingGlass();
    void mirrorMagnifyingGlass(Viewer *from, const QPoint &point);
    void updateMagnifyingGlassAction();
    void applyToViewerPanes(const std::function<void(Viewer *)> &action);
    // Set while the window itself moves the loupe, so a mirrored move does not bounce back.
    bool magnifierMirroring = false;
    // GoToDialog * goToDialog;
    OptionsDialog *optionsDialog;
    // page-edit: the small, non-modal window of the cut rail's gear menu, so the
    // page stays visible while the two mark colours change. It deletes itself on
    // close and the pointer follows it.
    QPointer<QWidget> cutColorsDialog;
    HelpAboutDialog *had;
    // ShortcutsDialog * shortcutsDialog;
    EditShortcutsDialog *editShortcutsDialog;

    //! ToolBars
#ifdef Y_MAC_UI
    YACReaderMacOSXToolbar *comicToolBar;
#else
    QToolBar *comicToolBar;
#endif

    //! Actions
    QAction *openAction;
#ifdef Q_OS_MACOS
    QAction *newInstanceAction; // needed in macos
#endif
    QAction *openFolderAction;
    QAction *openLatestComicAction;
    QList<QAction *> recentFilesActionList;
    QAction *clearRecentFilesAction;
    QAction *saveImageAction;
    // page-edit: opens the save panel from a normal read, without cut mode. The
    // panel also lists the copies already saved from the book.
    QAction *savedCopiesAction = nullptr;
    QAction *extractPagesAction;
    QAction *openComicOnTheLeftAction;
    QAction *openComicOnTheRightAction;
    QAction *goToPageOnTheRightAction;
    QAction *goToPageOnTheLeftAction;
    QAction *adjustWidthAction;
    QAction *adjustHeightAction;
    QAction *goToPageAction;
    // webtoon: the go-to window that offers the page of the file and the page
    // after slicing side by side
    QAction *webtoonGoToAction = nullptr;
    QAction *optionsAction;
    QAction *helpAboutAction;
    QAction *showMagnifyingGlassAction;
    QAction *setBookmarkAction;
    QAction *showBookmarksAction;
    QAction *leftRotationAction;
    QAction *rightRotationAction;
    QAction *showInfoAction;
    QAction *closeAction; // owns the Escape key; dispatches quit vs. cancel-mode
    QAction *exitAction; // File▸Close menu command, always quits
    QAction *openContainingFolderAction;
    QAction *locateInLibraryAction;
    QAction *deleteComicAction;
    QAction *permanentlyDeleteComicAction;
    QAction *openPreviousComicInNewWindowAction;
    QAction *openNextComicInNewWindowAction;
    QAction *openRandomComicAction;
    QAction *openRandomComicInNewWindowAction;

    // Cancels the topmost active mode (magnifier, translator, go-to-flow, fullscreen).
    // Returns true if a mode was cancelled, false if none was active.
    bool cancelActiveMode();
    QAction *doublePageAction;
    QAction *doubleMangaPageAction;
    // spread-join: joins the two halves of a page manga spread, single and double page mode
    QAction *spreadJoinAction = nullptr;
    QAction *spreadRescanAction = nullptr;
    // webtoon: turn a long strip into pages, drawing by drawing
    QAction *webtoonSlicingAction = nullptr;
    QAction *rescanWebtoonAction = nullptr;
    // webtoon: turn the page on screen sideways
    QAction *rotatePageAction = nullptr;
    // webtoon: the way back from a join, in one entry whose words say who joined
    // the page: your own join is cancelled, the machine's seam join is
    // dismantled, and a seam that was dismantled offers the automatic answer
    QAction *unjoinAction = nullptr;
    // webtoon: the line editor over the page on screen
    QAction *drawLineAction = nullptr;
    // webtoon: the undo history of the reader's own cuts
    QAction *webtoonUndoAction = nullptr;
    QAction *webtoonRedoAction = nullptr;
    // webtoon: open the book in the processing mode
    QAction *webtoonProcessingAction = nullptr;
    // webtoon: the strip of source pages beside the page
    QAction *webtoonSourceMapAction = nullptr;
    // webtoon: which colours of the comic are its paper
    QAction *backgroundAction = nullptr;
    QAction *continuousScrollAction;
    QAction *showShorcutsAction;
    QAction *showDictionaryAction;
    QAction *adjustToFullSizeAction;
    QAction *fitToPageAction;
    QAction *resetZoomAction;
    QAction *showZoomSliderlAction;
    QAction *increasePageZoomAction;
    QAction *decreasePageZoomAction;
    QAction *showFlowAction;

    // ocr: capture mode, its floating panel and the worker controller.
    QAction *ocrCaptureAction = nullptr;
    // ocr: the dialogue note over a page the reader turned, of any kind.
    QAction *ocrNoteAction = nullptr;
    // The one save key of the reader, dispatched by mode (see saveCurrentContext).
    QAction *saveAction = nullptr;
    // page-edit: the mode and the key that marks the page on screen.
    QAction *markModeAction = nullptr;
    QAction *markInAction = nullptr;
    QAction *markOutAction = nullptr;
    QAction *markInArrowAction = nullptr;
    QAction *markOutArrowAction = nullptr;
    QAction *markPageAction = nullptr;
    QAction *previewCutAction = nullptr;
    // page-edit: the segment list's keys, enabled only in cut mode.
    QAction *cutPrevSegmentAction = nullptr;
    QAction *cutNextSegmentAction = nullptr;
    QAction *cutSegmentStartAction = nullptr;
    QAction *cutSegmentEndAction = nullptr;
    // page-edit: the Split tile's key, on the reading area only so the page
    // number box keeps its Insert.
    QAction *cutSplitRowAction = nullptr;
    // page-edit: walk the plan one edit back or forward, from any of the three
    // entry points (keys, tiles, rail menu).
    QAction *cutUndoAction = nullptr;
    QAction *cutRedoAction = nullptr;
    // page-edit: the vertical cut flow on the left and the preview panel on the
    // right. Both are hidden outside their mode.
    YACReader::PageEdit::CutFlowPanel *cutFlowPanel = nullptr;
    QWidget *cutFlowSlot = nullptr;
    // The rail's thumbnails belong to the book, not to the visit: only a new
    // book or page set resets them (M13).
    QString cutRailKey;
    int cutRailSlides = -1;
    // page-edit: the plan as a list of segments, on the right of the page.
    YACReader::PageEdit::CutSegmentPanel *cutSegmentPanel = nullptr;
    QWidget *cutSegmentSlot = nullptr;
    YACReader::PageEdit::PreviewCutPanel *previewCutPanel = nullptr;
    // The question the preview asks every time it is turned on. It is not modal
    // through exec(): the page stays visible behind it.
    QPointer<YACReader::PageEdit::PreviewRuleDialog> previewRuleDialog;
    // The rule a save asked for from the floating panel, used by the dialog and
    // then cleared.
    std::optional<YACReader::PageEdit::CutRule> pendingSaveRule;
    // True while the writer runs on its worker thread: a second Ctrl+S must not
    // start a second write over the same output name.
    bool editedCopyInProgress = false;
    // page-edit: the comparison window of a book and one of its copies. It is a
    // top-level window of its own; the reader keeps its book and its marks open.
    YACReader::PageEdit::PairCompareWindow *pairCompareWindow = nullptr;
    Ocr::Panel *ocrPanel = nullptr;
    Ocr::Controller *ocrController = nullptr;
    // One worker and one model catalogue for the capture panel and the dialogue
    // of a turned webtoon slice.
    Ocr::Service *ocrService = nullptr;
    QPointer<Ocr::ModelManagerDialog> ocrModelManagerDialog;
    // ocr: the question a save asked before writing. Kept while it is on screen
    // so closing capture mode can take it down with the panel.
    QPointer<Ocr::SaveConfirmDialog> ocrSaveConfirmDialog;
    // ocr: the save context names the comic on screen, so it is rebuilt whenever
    // another comic is opened while capture mode stays on.
    void refreshOcrSaveContext();
    void resetOcrSessionForNewComic();
    void showOcrSaveConfirmation(const QString &message, const QString &confirmText);
    // ocr: which keys and mouse actions capture mode takes over, written from the
    // settings that own them.
    QString ocrCaptureNotes() const;

    QAction *showEditShortcutsAction;

    // Window settings, also offered by the context menu so they are not only on keys.
    QAction *toggleFullScreenAction = nullptr;
    QAction *toggleToolBarsAction = nullptr;

    // webtoon: the floating panel of the converted reader, shown from the View menu.
    QAction *webtoonPanelAction = nullptr;
    // The blocks of that window, each with its View -> Panels entry and key.
    QMenu *panelsMenu = nullptr;
    QList<QAction *> webtoonSectionActions;
    QAction *resetPanelLayoutAction = nullptr;

    // spread-join: the floating cross-page panel, shown from the View menu.
    QAction *spreadPanelAction = nullptr;

    QList<QAction *> mglassActions;
    QList<QAction *> loadedComicActions;

    QToolButton *openToolButton;

    // history: the panel sits beside the page in a window and floats over it in fullscreen,
    // so it is the same widget in two places
    QSplitter *historySplitter = nullptr;
    HistoryPanel *historyPanel = nullptr;
    // webtoon: the strip of source pages of the processing mode, a child of the
    // window so it does not scroll with the page.
    WebtoonSourceMap *webtoonSourceMap = nullptr;
    // The strip decodes the pages it shows after the reader stops scrolling.
    QTimer *webtoonSourceImageTimer = nullptr;
    void feedWebtoonSourceImages();
    // A diagnostic the window tests read: how many times the strip was rebuilt
    // from the book. Signals that describe one step share a single rebuild
    // (W131).
    int webtoonSourceMapRefreshes = 0;
    // The signals of one step each ask for a strip refresh; they share one
    // queued rebuild instead of running it once per signal (W131).
    bool webtoonSourceMapUpdatePending = false;
    void scheduleWebtoonSourceMapUpdate(bool follow = false);
    // The machine's lines and compressed bands of every page the strip shows,
    // not only of the page of the current slice.
    void feedWebtoonSourceMarks();
    // The book the strip's per-page data belongs to. A new book has to drop the
    // rows of the old one instead of showing them on the same page numbers.
    QString webtoonSourceMapBookPath;
    QAction *showHistoryPanelAction = nullptr;
    // where the panel goes: the splitter or over the page
    void placeHistoryPanel();
    // webtoon: the source strip floats over the reader area, not in its layout.
    void placeWebtoonSourceMap();
    void updateWebtoonSourceMap();
    void updateWebtoonUndoActions();
    // the comic on screen, which the panel highlights and which selects its first tab
    void updateHistoryPanelComic();

    YACReaderSlider *zoomSliderAction;

    HttpVersionChecker *versionChecker;
    QString previousComicPath;
    QString nextComicPath;
    // compare: the window tests drive a pane into the empty state directly - reaching it
    // through a deletion needs a confirmation dialog that cannot be answered offscreen.
    friend class ::MainWindowViewerTest;

    //! Método que inicializa el interfaz.
    void setupUI();
    void createActions();
    // compare: both panes exist for the life of the window, so nothing has to be configured
    // when the comparison opens; they share the same action table and context menu policy.
    void setupComparePane();
    void setupPane(Viewer *pane);
    void addPaneActions(Viewer *pane);
    QAction *addActionWithShortcut(const QString &text, const QString &shortcutKey);
    void createToolBars();
    void refreshRecentFilesActionList();
    void clearRecentFiles();
    void getSiblingComics(QString path, QString currentComic);
    void setActionsEnabled(bool enabled);
    // locate-in-library: the action is only useful while the active pane is a comic that
    // came from a library. Kept apart from setActionsEnabled() because the comparison has
    // one pane of each kind.
    void updateLocateInLibraryAction();
    void setMglassActionsEnabled(bool enabled);
    void setLoadedComicActionsEnabled(bool enabled);
    void syncModeActions(bool manga, bool continuousScroll);
    // Switches the window mode without asking: the same thing the F key, the context menu
    // and the options dialog do, so the state cannot drift between them.
    void applyFullScreen(bool enabled);
    void applySavedReaderMode();
    // compare: how one comic asks to be read. Continuous scroll and manga order come from the
    // library record, not from the preferences, so each pane applies them on its own.
    struct ReaderMode {
        bool manga = false;
        bool continuousScroll = false;
    };
    ReaderMode readerModeFor(YACReader::FileType type) const;
    void applyReaderModeTo(Viewer *pane, const ReaderMode &mode) const;
    void applyLibraryReaderMode(YACReader::FileType type);

    //! Manejadores de evento:
    void resizeEvent(QResizeEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;

    QSettings *settings;

    ComicDB currentComicDB;
    QList<ComicDB> siblingComics;
    // unified-library: every sibling carries its library, because the list can mix them
    QStringList siblingRoots;
    QList<quint64> siblingLibraryIds;
    QString siblingPath(qint32 index) const;
    quint64 siblingLibraryId(qint32 index) const;
    // One comic the window can move to: an entry of the order it already has, a row the
    // library picked, or a plain file next to the one on screen.
    struct ComicTarget {
        qint32 siblingIndex = -1;
        qint64 comicId = -1;
        quint64 libraryId = 0;
        QString root;
        QString path;
    };
    std::optional<ComicTarget> comicInDirection(qint32 step) const;
    std::optional<ComicTarget> randomComicTarget();
    // The same target, taken from a pane's state instead of the window's own fields.
    ComicTarget targetFromPane(const PaneState &pane) const;
    // moves this window to `target`, the way the previous/next actions do
    void openTarget(const ComicTarget &target);
    // the command line that opens the target in a window of its own
    QStringList launchArgumentsFor(const ComicTarget &target) const;
    QStringList launchArgumentsFor(const ComicTarget &target, const YACReader::OpenComicSource &comicSource) const;
    void startNewViewer(const QStringList &arguments);
    // a list that holds a single comic cannot be jumped around
    void showOnlyOneComicNotice();
    // Records what is on screen, so "Open latest comic" can bring it back with its library.
    void rememberCurrentComic();
    // the library of the comic on screen, 0 when it was not opened from one
    quint64 currentLibraryId() const;
    // a reading list can have a comic more than once, so the current comic is tracked by position
    qint32 currentSiblingIndex = -1;
    void storeCurrentComicInSiblings();
    bool isClient;
    QString startComicPath;
    quint64 libraryId = 0;
    OpenComicSource source { OpenComicSource::Folder, 0 };
    // unified-library: the type of the unified page, which it asked the library for. It is
    // used instead of the type of every comic and is never written back.
    std::optional<YACReader::FileType> readerTypeOverride;

protected:
    void closeEvent(QCloseEvent *event) override;
    // Tab reaches the toolbar, but the arrow keys are window shortcuts for the
    // previous/next page: while the focus is among the tool buttons they move
    // the focus instead.
    bool eventFilter(QObject *watched, QEvent *event) override;
    void sendComic();
    void updatePrevNextActions(bool thereIsPrevious, bool thereIsNext);
    void afterLaunchTasks();
    void applyTheme(const Theme &theme) override;

public:
    MainWindowViewer();
    ~MainWindowViewer() override;
};

}

#endif
