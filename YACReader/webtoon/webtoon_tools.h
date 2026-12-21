#ifndef WEBTOON_TOOLS_H
#define WEBTOON_TOOLS_H

#include "webtoon_slicer.h"

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>

class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QToolButton;
class QWidget;

namespace YACReader {
namespace Panels {
class ToolPanel;
class ToolSection;
} // namespace Panels
} // namespace YACReader

// webtoon: the tools of the converted reader, as the sections of one tool
// window. The window is owned by the reading pane; this class builds what goes
// in it and is the one the viewer talks to.
//
// The sections are the reader's groups, not a list of widgets: **Page** (the
// joins, the orientation and the jump), **Cut** (the manual cut and what the
// session does with it), **View** (the source pages or the sliced ones),
// **History** (the steps of the active history) and **Settings** (measurement,
// storage, fade, the help), which stays behind the window's gear.
//
// It is a view of the reader's state, never the owner of it: the buttons ask the
// viewer to act, and the setters below are how the viewer tells the sections
// what is on screen.
class WebtoonTools : public QObject
{
    Q_OBJECT
public:
    explicit WebtoonTools(QObject *parent = nullptr);

    // The buttons of the orientation group. The viewer maps each one to a
    // Webtoon::PageTransform.
    enum PageTransformRequest {
        FlipHorizontal,
        FlipVertical,
        RotateCounterClockwise,
        RotateClockwise,
        Rotate180,
        ResetTransform
    };

    // What taking the page on screen apart would do, as the viewer decided it.
    // `Manual` is a join the reader made; `Automatic` is a seam join the machine
    // made; `Fold` is the machine's page rule that folded two drawings of one
    // file page together. The kind is internal: all three show one `Cancel the
    // join` entry. `None` is a page that is not joined, and then the Join group
    // offers no way back at all.
    enum class UnjoinAction {
        None,
        Manual,
        Automatic,
        Fold,
    };

    // Builds the status line and the sections into `panel`, in the default
    // order, and restores the order the reader left.
    void build(YACReader::Panels::ToolPanel *panel);
    YACReader::Panels::ToolPanel *panel() const;

    // The settings block behind the gear. The tools themselves are one flat
    // surface (see `buildContent`), not a stack of sections: the reader sees every
    // action the page offers at once.
    YACReader::Panels::ToolSection *settingsSection() const;

    // `stage` is the line the reader reads first ("Measuring", "Ready", ...).
    // The numbers are the pages whose shape is known, the pages whose content is
    // known, the seams sampled and the virtual pages once they are exact.
    // `progressNote` is the second line under the numbers: how fast the sweep is
    // moving, how much is left, or why it is not moving at all. `readPages` is
    // the pages the sequential loader has delivered, so the bar follows the read
    // itself while the file is still opening; pass -1 once it is done.
    void setStatus(const QString &stage, int measuredPages, int totalPages, int measuredContent,
                   int seamsMeasured, int seamsTotal, int virtualPages, const QString &progressNote,
                   int readPages = -1, const QString &explanation = QString());
    // Why the book is taking time, from what the reader detected: the first or
    // a resumed measurement, and a solid archive when the backend reported it.
    // An empty string hides the line and gives its height back.
    void setWaitExplanation(const QString &text);
    // Where the page on screen comes from: the bands it is made of, in reading
    // order, and the rule that made the boundary above it. The band count is not
    // the number of file pages: a page can hold two drawings of one page, which
    // the line says in its own words because it is not a join.
    void setLocation(const QVector<Webtoon::Slice> &bands, Webtoon::CutRule rule);
    // The last thing that happened outside the page: where the cut table was
    // written, or why it was not. An empty string hides the line.
    void setNotice(const QString &text);
    void setKeptColours(int count);
    // What the reader did to the layer: how many lines, how many dropped ranges,
    // and whether it has edits that are not on disk yet.
    void setUserLayer(int cuts, int removed, bool dirty);
    // Whether the line editor is on. The Cut section then offers the save and
    // exit buttons instead of the browsing controls.
    void setDrawingActive(bool active);
    bool isDrawingActive() const;
    void setViewSource(bool source);
    // The whole page's switch. Its label follows the state: the sliced page
    // offers the whole one, and the whole page offers the way back.
    void setWholePage(bool whole);
    bool isWholePage() const;
    // The read-only preview of the draft's cut.
    void setPreview(bool preview);
    bool isPreview() const;
    // What the pointer selected in the line editor. The Cut section shows the
    // two actions that make sense for it: enable/disable a machine line, or
    // delete a user line. An empty selection hides the row.
    void setSelectedLine(int row, bool automatic, bool disabled, bool user);
    // The undo steps of the active history, in order, and which one is current.
    void setHistory(const QStringList &steps, int current);
    // Which page actions the page on screen can take, so the buttons grey out
    // instead of doing nothing.
    void setPageActions(bool joinPrevious, bool joinNext);
    // Whether the page on screen hides rows a restore could bring back. The
    // button is not shown when there is nothing to restore.
    void setRestoreAvailable(bool available);
    // The one way back the page on screen offers, and the words that say what the
    // click will do: cancel the reader's own join, dismantle the machine's seam
    // join (its answer is kept), or put a seam the reader dismantled back. `None`
    // hides the action.
    void setUnjoinAction(UnjoinAction action);
    // The key the window bound to the manual cut switch, as the reader sees it
    // (`Shift+X`), or an empty string when it has none. The button's tooltip and
    // the help show it; the panel does not own the key and never reads the
    // shortcut settings itself.
    void setManualCutKey(const QString &key);
    // The keys that run the tools, by the object name of their button
    // (`webtoonUndo` -> `Ctrl+Z`). Every tile has a second line for its key, and
    // an id that is missing (or an empty string) leaves that line blank: a tool
    // without a key says nothing rather than "unbound". The panel never reads
    // the shortcut settings itself; the window pushes this map.
    void setKeyHints(const QHash<QString, QString> &keys);

signals:
    // A setting of the tools changed and was written to the configuration.
    void optionsChanged();
    void backgroundRequested();
    void joinWithPreviousRequested();
    void joinWithNextRequested();
    // The reader asked to take the page on screen apart where it was joined,
    // whoever made the join.
    void unjoinRequested();
    // One of `PageTransformRequest`.
    void pageTransformRequested(int request);
    void goToRequested();
    void rescanRequested();
    // The reader's switch over the background sweep.
    void sweepPauseChanged(bool paused);
    // The reader asked for the cut table of the open book.
    void exportCutsRequested();
    // The reader asked for the corrections and the measurement of the open book
    // as one dataset.
    void exportDatasetRequested();
    // The reader asked for the cut data of the open book to be written now.
    void saveDataRequested();
    // The line editor button: on enters the drawing state, off leaves it (and
    // saves).
    void drawLineToggled(bool active);
    // The save key of the reader: writes the layer and stays in the manual cut.
    void saveRequested();
    // "Save and exit": write the layer and leave the manual cut.
    void saveExitRequested();
    // "Discard changes and exit": leave the manual cut and put the layer back
    // to its state on entry, without writing it.
    void cancelExitRequested();
    // The history's undo and redo, from either pair of buttons.
    void undoRequested();
    void redoRequested();
    void showWholePageRequested();
    // The selected line's two actions.
    void lineEnabledRequested(bool enabled);
    void lineDeleteRequested();
    // The view segmented control.
    void viewSourceChanged(bool source);
    // The whole-page switch: a look at the page, not a stored reading
    // preference. The View section's Original page control is the one that is
    // kept.
    void manualWholePageToggled(bool whole);
    // The preview of the cut the layer draws.
    void previewToggled(bool preview);
    // The step buttons and their field: how many pages to move, signed.
    void stepRequested(int step);
    // The reader clicked a step of the history list.
    void historyStepRequested(int step);

private:
    void buildStatus(YACReader::Panels::ToolPanel *panel);
    QWidget *buildContent(YACReader::Panels::ToolPanel *panel);
    QWidget *buildSettingsContent(YACReader::Panels::ToolPanel *panel);
    void applyFadeSettings();
    // Sets the explanation line; returns true when its text changed.
    bool applyExplanation(const QString &text);
    // A row appeared or went: keep the whole surface on screen without a scroll.
    void fitWindow();
    // The Join group holds three actions that appear and go independently; the
    // group is on screen while any of them is.
    void updateJoinGroupVisibility();

    // One button of the surface: the button itself and the two lines it paints,
    // the name of the tool and the key that runs it. The button has no text of
    // its own, so a name that follows the state (`Whole page` / `Current cut`)
    // is set on the label, not on the button.
    struct ToolTile {
        QLabel *name = nullptr;
        QLabel *key = nullptr;
    };
    QHash<QString, ToolTile> tiles;
    void setTileName(const QString &id, const QString &text);

    // A group of the flat surface: its heading, the body the heading folds, and
    // the grid of two columns inside it (X30, X32). A group the page cannot use
    // is hidden whole, heading included.
    struct ToolGroup {
        QWidget *root = nullptr;
        QWidget *body = nullptr;
        QPushButton *header = nullptr;
    };
    QHash<QString, ToolGroup> groups;
    void setGroupVisible(const QString &id, bool visible);

    YACReader::Panels::ToolPanel *host = nullptr;
    YACReader::Panels::ToolSection *settings = nullptr;
    // The rows of the flat surface. The page's own tools, the cut's browsing
    // controls and the session's save controls are the same surface in different
    // states: a row that cannot act on this page is hidden, not folded.
    QWidget *navRow = nullptr;
    QWidget *orientationRow = nullptr;
    QWidget *joinRow = nullptr;
    QWidget *browseCutRow = nullptr;
    QWidget *sessionRow = nullptr;
    QWidget *viewRow = nullptr;

    QLabel *stageLabel = nullptr;
    QLabel *countsLabel = nullptr;
    QLabel *explanationLabel = nullptr;
    QLabel *locationLabel = nullptr;
    QLabel *layerLabel = nullptr;
    QLabel *noticeLabel = nullptr;
    QProgressBar *progress = nullptr;

    QPushButton *joinPreviousButton = nullptr;
    QPushButton *joinNextButton = nullptr;
    QPushButton *unjoinButton = nullptr;
    QPushButton *drawButton = nullptr;
    QPushButton *rotateLeftButton = nullptr;
    QPushButton *rotateRightButton = nullptr;
    QPushButton *rotate180Button = nullptr;
    QPushButton *resetTransformButton = nullptr;
    QPushButton *flipHorizontalButton = nullptr;
    QPushButton *flipVerticalButton = nullptr;
    QPushButton *sourceButton = nullptr;
    QPushButton *slicedButton = nullptr;
    QSpinBox *stepSpinBox = nullptr;
    QSpinBox *viewWindowSpinBox = nullptr;
    QPushButton *stepBackButton = nullptr;
    QPushButton *stepForwardButton = nullptr;
    QPushButton *goToButton = nullptr;

    QPushButton *saveButton = nullptr;
    QPushButton *saveExitButton = nullptr;
    QPushButton *cancelExitButton = nullptr;
    QPushButton *undoButton = nullptr;
    QPushButton *redoButton = nullptr;
    QPushButton *showWholePageButton = nullptr;
    QPushButton *previewButton = nullptr;
    QPushButton *restoreBandsButton = nullptr;
    QWidget *selectedLineRow = nullptr;
    QLabel *selectedLineLabel = nullptr;
    QPushButton *enableLineButton = nullptr;
    QPushButton *deleteLineButton = nullptr;

    QListWidget *historyList = nullptr;

    QPushButton *backgroundButton = nullptr;
    QPushButton *resetPanelButton = nullptr;
    QPushButton *rescanButton = nullptr;
    QPushButton *exportButton = nullptr;
    QCheckBox *sweepPause = nullptr;
    QCheckBox *cutWheelScrollOnly = nullptr;
    QCheckBox *cutArrowsScrollOnly = nullptr;
    QPushButton *saveDataButton = nullptr;
    QCheckBox *dataDatabase = nullptr;
    QCheckBox *dataSidecar = nullptr;
    QCheckBox *dataMeasurement = nullptr;
    QCheckBox *fadeCheckBox = nullptr;
    QDoubleSpinBox *opacitySpinBox = nullptr;
    QPushButton *helpHeader = nullptr;
    QScrollArea *helpScroll = nullptr;
    QLabel *helpLabel = nullptr;

    QString manualCutKey;
    QString manualCutTip;
    QString manualCutHelpBase;
    bool drawingActive = false;
    bool wholePage = false;
    bool preview = false;
    bool selectedLineDisabled = false;
    bool selectedLineIsUser = false;
    int keptColours = 0;
};

#endif // WEBTOON_TOOLS_H
