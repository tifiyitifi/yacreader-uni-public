#ifndef YACREADER_COMPARE_DUPL_PANEL_SECTION_H
#define YACREADER_COMPARE_DUPL_PANEL_SECTION_H

#include "dupl_settings.h"
#include "shortcuts_manager.h"

#include <QStringList>
#include <QVector>
#include <QWidget>

class QAction;
class QCheckBox;
class QComboBox;
class QGroupBox;
class QLabel;
class QScrollArea;
class QSettings;
class QSpinBox;
class QTabWidget;
class QToolButton;
class QVBoxLayout;

namespace YACReader {
namespace Compare {
namespace Dupl {

// What a mark action asks for. The pages themselves are resolved by the window from the row
// that is selected, because one page of the row belongs to each book, not to each pane.
enum class MarkAction {
    DeleteLeft = 0,
    DeleteRight,
    DeleteBoth,
    SaveLeft,
    SaveRight,
    SaveBoth,
    SaveWholeLeft,
    SaveWholeRight,
    SaveWholeBoth
};

// One line of the results: a pair as the two panes show it, so the section does not need to
// know which book is on which side. The window builds these from the session, which is keyed by
// book, and turns them around after a swap.
struct PanelRow {
    int leftPage = -1;
    int rightPage = -1;
    double difference = 0.0;
    // The greedy pass kept this pair: in that view a page owns at most one pair.
    bool locked = true;
};

// The duplicate page section of the side panel: the differences and the red boxes, the list
// options, the run and its progress, the mark actions, and the groups with the table of pairs.
//
// The order is the user's, top to bottom: the tools of the comparison stay at the top of the
// panel, and everything under them scrolls as one column - the differences, the list options,
// the analysis and its marks, the groups and the results table. A marking action sits right
// above the table it acts on, and the column never splits into a fixed half and a scrolling
// one, so nothing is cut off when the panel is short.
//
// It owns no analysis and no state of the session: the window feeds it the pages, the progress
// and the pairs, and it reports back what the user asked for. That keeps the panel a view of
// the window's state, the same way the four tools only mirror their actions.
class PanelSection : public QWidget
{
    Q_OBJECT
public:
    // `store` is the window's settings file, where the shape of the panel is written back.
    explicit PanelSection(QSettings *store, QWidget *parent = nullptr);

    // The window's action that starts a run. The section draws its own button for it, so the
    // panel has one place to start the analysis and no second shortcut.
    void setAnalyzeAction(QAction *action);
    // The tools of the comparison, docked above the actions. The section only hosts them.
    void setToolsWidget(QWidget *tools);

    // The values the inline controls show. A change made by the user is emitted and saved by
    // the window; this call is how the window opens the panel on the settings in use.
    void setSettings(const Settings &settings);
    const Settings &settings() const { return current; }
    // Whether a comparison that comes from the library runs the detection by itself. It is a
    // behaviour of the window, not a detection value, so it has its own call and its own signal.
    void setAutoAnalyseFromLibrary(bool enabled);

    // A run in flight, and how many of its pages it has read.
    void setRunning(bool running);
    void setProgress(int decoded, int totalPages);
    // The pairs of the last run, in pane order. In the greedy view only the locked ones are
    // listed; `skippedPages` is added to the count when it is not 0. `deletedPages` is how many
    // pages the user marked so far, for the same line.
    void setRows(const QVector<PanelRow> &rows, ViewMode viewMode, int skippedPages,
                 bool stale, int deletedPages, int savedPages = 0);
    // The table of the pairs, put under the list options. The section only lays it out: the
    // window owns it and fills it.
    void setResultsView(QWidget *view);
    // The shared merge preview of the export. It shares the groups frame with the results as
    // a second tab; the window owns the view and its model.
    void setMergePreviewView(QWidget *view);
    // Where the panel sits: the button then points to the other side.
    void setPanelOnLeft(bool onLeft);
    // No pair, no count: a new run, a replaced comic, the end of the comparison.
    void clearResult();
    // A message instead of the counts, for the states where there is nothing to pair (the
    // same comic in both panes, a pane that is still loading). An empty string clears it.
    void setNotice(const QString &notice);
    // The files the two books were last exported to: the panel names them under the export tile
    // and offers to open their folder. An empty list hides the line; a file that has been moved
    // away is still named, so the folder can still be opened.
    void setExportedFiles(const QStringList &paths);
    // Whether the folder of the next export is worth opening. It is true as soon as both panes
    // have a comic: the button then opens the folder the merge would write to, even before
    // there is a file, and the window asks which folder to use when the two comics live apart.
    void setExportFolderAvailable(bool available);
    // A detection parameter changed after the last run: the pairs on screen no longer
    // describe the settings, and the run is made again only when the user asks for it.
    void setStale(bool stale);
    bool isStale() const { return stale; }
    // What the two pages on screen are to each other: a pair with N differences, a pair with
    // nothing over the threshold, a page that is not in the result, a pair marked as a
    // mistake. An empty string hides the line.
    void setPairState(const QString &text);

    // A mark action is only meaningful on a pair that is selected; until the results table
    // exists these stay disabled. The three tiles are pressed while their page or pair carries
    // the mark, so the same button takes it back. The two arrows follow the window's own
    // history, which may be empty even while there is a pair to mark.
    void setMarkStates(bool canMark,
                       bool leftDeleted, bool rightDeleted, bool bothDeleted,
                       bool leftSaved, bool rightSaved, bool bothSaved,
                       bool leftWholeSaved, bool rightWholeSaved, bool bothWholeSaved,
                       bool canUndo, bool canRedo);
    // The export tile does not depend on an analysed run: marks alone decide what it writes.
    // The window enables it while both books are present and at least one page is not deleted.
    void setExportEnabled(bool enabled);

signals:
    void cancelRequested();
    // The user asked for the panel to move to the other side of the pages.
    void sideChangeRequested();
    // `detection` is true when the change is to a parameter that decides what a pair is; the
    // others only change what is drawn from the pairs that are already known.
    void settingsChanged(const YACReader::Compare::Dupl::Settings &settings, bool detection);
    // The user chose the other compare-key layout: the window saves it and gives its two
    // actions and tool tiles the new meaning.
    void compareKeysChanged(::CompareKeysLayout layout);
    // The user chose whether a comparison opened from the library runs the detection by itself.
    void autoAnalyseChanged(bool enabled);
    void markRequested(YACReader::Compare::Dupl::MarkAction action);
    void undoRequested();
    void redoRequested();
    // The user asked to export the marked pages (one merged archive or two separate ones).
    void exportRequested();
    // The user asked to open the export location: the merged file's folder when there is a
    // file, the folder the next merge would write to otherwise.
    void exportLocationRequested();

private:
    void buildUi();
    void buildHighlightGroup(QVBoxLayout *layout);
    void buildResultsGroup(QVBoxLayout *layout);
    void buildGroupsHeader(QVBoxLayout *layout);
    QWidget *buildActionArea();
    void openSettingsDialog();

    void changeEvent(QEvent *event) override;
    void refreshMarkIcons();

    void updateSummary();
    void updateMarkButtons();
    void updateStaleColor();
    void updateMergedFile();
    void writeControls();
    void readControls(bool detection);
    void readDisplayOptions();
    void readViewMode();
    void updateEnabledState();
    int visiblePairCount() const;

    QSettings *store = nullptr;
    Settings current;
    // The behaviour of a comparison opened from the library: the panel only carries the value
    // to its settings dialog and back.
    bool autoAnalyseFromLibrary = true;
    // Set while the controls are written from `current`, so their signals are not taken for
    // a change of the user.
    bool updating = false;

    QVBoxLayout *rootLayout = nullptr;
    QScrollArea *settingsScroll = nullptr;
    QVBoxLayout *contentLayout = nullptr;
    QGroupBox *toolsGroup = nullptr;
    QVBoxLayout *toolsGroupLayout = nullptr;
    QGroupBox *groupsGroup = nullptr;
    QVBoxLayout *groupsLayout = nullptr;
    QWidget *resultsView = nullptr;
    QWidget *mergePreviewView = nullptr;
    QTabWidget *groupsTabs = nullptr;

    QToolButton *sideButton = nullptr;
    QToolButton *settingsButton = nullptr;
    QToolButton *analyzeButton = nullptr;
    QLabel *analyzeName = nullptr;
    QAction *analyzeAction = nullptr;
    QLabel *summary = nullptr;
    QLabel *staleNotice = nullptr;
    QLabel *pairState = nullptr;
    QToolButton *cancelButton = nullptr;

    QToolButton *deleteLeftButton = nullptr;
    QToolButton *deleteRightButton = nullptr;
    QToolButton *deleteBothButton = nullptr;
    QToolButton *saveLeftButton = nullptr;
    QToolButton *saveRightButton = nullptr;
    QToolButton *saveBothButton = nullptr;
    QToolButton *saveWholeLeftButton = nullptr;
    QToolButton *saveWholeRightButton = nullptr;
    QToolButton *saveWholeBothButton = nullptr;
    QToolButton *undoButton = nullptr;
    QToolButton *redoButton = nullptr;
    QToolButton *exportButton = nullptr;
    // Under the export tile: the files of the last export, if there are any, and the way to
    // their folder. Both are usable before an export too: there is a folder the new file would
    // go to.
    QLabel *mergedHint = nullptr;
    QToolButton *openMergedButton = nullptr;
    QStringList exportedPaths;
    bool exportFolderAvailable = false;

    QCheckBox *highlightEnabled = nullptr;
    QSpinBox *highlightSensitivity = nullptr;
    QSpinBox *maxBoxes = nullptr;

    QComboBox *viewMode = nullptr;

    QVector<PanelRow> rows;
    ViewMode lastViewMode = ViewMode::Full;
    QString notice;
    int decoded = 0;
    int totalPages = 0;
    int skipped = 0;
    int deletedPages = 0;
    int savedPages = 0;
    bool running = false;
    bool hasResult = false;
    bool stale = false;
    bool markEnabled = false;
    bool exportEnabled = false;
    bool undoEnabled = false;
    bool redoEnabled = false;
    bool leftMarked = false;
    bool rightMarked = false;
    bool bothMarked = false;
    bool leftSaved = false;
    bool rightSaved = false;
    bool bothSaved = false;
    bool leftWholeSaved = false;
    bool rightWholeSaved = false;
    bool bothWholeSaved = false;
};

}
}
}

#endif // YACREADER_COMPARE_DUPL_PANEL_SECTION_H
