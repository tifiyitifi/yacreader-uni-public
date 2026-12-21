#include "webtoon_tools.h"

#include "configuration.h"
#include "panels/panel_layout_store.h"
#include "panels/tool_panel.h"
#include "panels/tool_section.h"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

// One tile of the surface: the name of the tool on top and its key under it,
// like the tiles of the comparison's side column. The height fits the two
// lines, and the width is a floor rather than a size: the two columns share the
// window.
constexpr int kTileHeight = 46;
constexpr int kTileMinWidth = 56;
constexpr int kTileNamePixelSize = 12;
constexpr int kTileKeyPixelSize = 10;

QFont boldFont(const QFont &font)
{
    QFont bold = font;
    bold.setBold(true);
    return bold;
}

} // namespace

WebtoonTools::WebtoonTools(QObject *parent)
    : QObject(parent)
{
}

void WebtoonTools::build(YACReader::Panels::ToolPanel *panel)
{
    if (panel == nullptr || host != nullptr) {
        return;
    }
    host = panel;
    // The grouped two-column surface is a new shape of these tools: a size stored
    // for the single-row surface is not this window's size, so it is dropped once.
    // The old panel's own size must not be adopted back on the next opening.
    if (panel->applyContentRevision(5)) {
        Configuration::getConfiguration().setWebtoonPanelSizeSet(false);
    }

    buildStatus(panel);
    panel->setContent(buildContent(panel));

    settings = new YACReader::Panels::ToolSection(QStringLiteral("webtoon.settings"));
    settings->setObjectName(QStringLiteral("webtoonSettingsSection"));
    settings->setTitle(tr("Settings and diagnostics"));
    settings->setContent(buildSettingsContent(panel));
    settings->setClosable(true);
    panel->addSection(settings);

    // The measurement and the storage are opened on purpose: they are behind
    // the gear, not one of the tools the reader starts with.
    panel->setSettingsSection(settings->id());
    panel->restoreSectionOrder();

    setDrawingActive(false);
    applyFadeSettings();
}

YACReader::Panels::ToolPanel *WebtoonTools::panel() const
{
    return host;
}

YACReader::Panels::ToolSection *WebtoonTools::settingsSection() const
{
    return settings;
}

void WebtoonTools::buildStatus(YACReader::Panels::ToolPanel *panel)
{
    auto *info = new QWidget;
    info->setObjectName(QStringLiteral("webtoonInfoBar"));
    auto *infoLayout = new QVBoxLayout(info);
    infoLayout->setContentsMargins(0, 0, 0, 0);
    infoLayout->setSpacing(2);

    stageLabel = new QLabel(info);
    stageLabel->setProperty("muted", true);
    stageLabel->setObjectName(QStringLiteral("webtoonStage"));
    stageLabel->setWordWrap(true);
    infoLayout->addWidget(stageLabel);

    progress = new QProgressBar(info);
    progress->setObjectName(QStringLiteral("webtoonProgress"));
    progress->setTextVisible(false);
    progress->setFixedHeight(3);
    progress->setRange(0, 1000);
    progress->setValue(0);
    infoLayout->addWidget(progress);

    countsLabel = new QLabel(info);
    countsLabel->setProperty("muted", true);
    countsLabel->setObjectName(QStringLiteral("webtoonCounts"));
    countsLabel->setWordWrap(true);
    infoLayout->addWidget(countsLabel);

    explanationLabel = new QLabel(info);
    explanationLabel->setProperty("muted", true);
    explanationLabel->setObjectName(QStringLiteral("webtoonExplanation"));
    explanationLabel->setWordWrap(true);
    explanationLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    explanationLabel->hide();
    infoLayout->addWidget(explanationLabel);

    locationLabel = new QLabel(info);
    locationLabel->setProperty("muted", true);
    locationLabel->setObjectName(QStringLiteral("webtoonLocation"));
    locationLabel->setWordWrap(true);
    locationLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    locationLabel->hide();
    infoLayout->addWidget(locationLabel);

    layerLabel = new QLabel(info);
    layerLabel->setProperty("muted", true);
    layerLabel->setObjectName(QStringLiteral("webtoonLayers"));
    layerLabel->setWordWrap(true);
    layerLabel->hide();
    infoLayout->addWidget(layerLabel);

    noticeLabel = new QLabel(info);
    noticeLabel->setProperty("muted", true);
    noticeLabel->setObjectName(QStringLiteral("webtoonNotice"));
    noticeLabel->setWordWrap(true);
    noticeLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    noticeLabel->hide();
    infoLayout->addWidget(noticeLabel);

    panel->setStatusWidget(info);
}

QWidget *WebtoonTools::buildContent(YACReader::Panels::ToolPanel *panel)
{
    Q_UNUSED(panel);

    // The tools are groups of two columns. A group holds the actions of one kind
    // — the join, the cut, the view, the turn, the jump — two per row, so a
    // label keeps its word instead of shrinking to a letter. A group the page
    // cannot use is hidden whole, heading included (X31). A heading folds its
    // body only when the reader asks: every group starts open, and the help
    // starts closed (X30, X32).
    auto *content = new QWidget;
    content->setObjectName(QStringLiteral("webtoonToolsContent"));
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    struct Group {
        QWidget *root = nullptr;
        QWidget *body = nullptr;
        QGridLayout *grid = nullptr;
        QPushButton *header = nullptr;
    };
    const auto addGroup = [this, content, layout](const QString &id, const QString &title, bool openByDefault) {
        Group group;
        group.root = new QWidget(content);
        group.root->setObjectName(QStringLiteral("webtoon%1Group").arg(id));
        auto *column = new QVBoxLayout(group.root);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(4);

        group.header = new QPushButton(group.root);
        group.header->setObjectName(QStringLiteral("webtoon%1Header").arg(id));
        group.header->setText(title);
        group.header->setCheckable(true);
        group.header->setFlat(true);
        group.header->setProperty("groupHeader", true);
        group.header->setFixedHeight(24);
        group.header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        group.header->setCursor(Qt::PointingHandCursor);

        group.body = new QWidget(group.root);
        group.grid = new QGridLayout(group.body);
        group.grid->setContentsMargins(0, 0, 0, 0);
        group.grid->setSpacing(6);
        group.grid->setColumnStretch(0, 1);
        group.grid->setColumnStretch(1, 1);

        column->addWidget(group.header);
        column->addWidget(group.body);
        layout->addWidget(group.root);

        bool open = openByDefault;
        if (QSettings *settings = YACReader::Panels::PanelLayoutStore::shared().settings()) {
            open = settings->value(QStringLiteral("panels/v1/fold/%1/%2").arg(host->layoutId(), id.toLower()),
                                   openByDefault)
                           .toBool();
        }
        {
            const QSignalBlocker blocker(group.header);
            group.header->setChecked(open);
        }
        group.header->setText((open ? QStringLiteral("\u25BE ") : QStringLiteral("\u25B8 ")) + title);
        group.body->setVisible(open);
        connect(group.header, &QPushButton::toggled, this, [this, group, id, title](bool open) {
            const int released = open || group.body == nullptr ? 0 : group.body->height() + 4;
            group.body->setVisible(open);
            group.header->setText((open ? QStringLiteral("\u25BE ") : QStringLiteral("\u25B8 ")) + title);
            if (QSettings *settings = YACReader::Panels::PanelLayoutStore::shared().settings()) {
                settings->setValue(QStringLiteral("panels/v1/fold/%1/%2").arg(host->layoutId(), id.toLower()), open);
            }
            fitWindow();
            if (!open && host != nullptr) {
                // After the layout has taken the body out, so the height it asks
                // for is the one of the groups left open.
                YACReader::Panels::ToolPanel *panel = host;
                QTimer::singleShot(0, panel, [panel, released] { panel->shrinkToContent(released); });
            }
        });

        groups.insert(id.toLower(), ToolGroup { group.root, group.body, group.header });
        return group;
    };
    const auto addButton = [this](QWidget *owner, const QString &text, const QString &name, const QString &tip) {
        // A tile, not a text button: the name and the key are two lines of
        // labels inside it, so the key under a tool is read as the key of that
        // tool. The button keeps no text of its own; the labels take no mouse
        // events, so the whole tile is one click target.
        auto *button = new QPushButton(owner);
        button->setObjectName(name);
        button->setToolTip(tip);
        button->setProperty("keyedTile", true);
        button->setMinimumSize(kTileMinWidth, kTileHeight);
        button->setFixedHeight(kTileHeight);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *content = new QVBoxLayout(button);
        content->setContentsMargins(2, 2, 2, 2);
        content->setSpacing(0);
        content->addStretch(1);

        auto *nameLabel = new QLabel(text, button);
        nameLabel->setObjectName(name + QStringLiteral("Name"));
        nameLabel->setAlignment(Qt::AlignCenter);
        nameLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        nameLabel->setFocusPolicy(Qt::NoFocus);
        QFont nameFont = nameLabel->font();
        nameFont.setPixelSize(kTileNamePixelSize);
        nameLabel->setFont(nameFont);

        auto *keyLabel = new QLabel(button);
        keyLabel->setObjectName(name + QStringLiteral("Key"));
        keyLabel->setAlignment(Qt::AlignCenter);
        keyLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        keyLabel->setFocusPolicy(Qt::NoFocus);
        QFont keyFont = keyLabel->font();
        keyFont.setPixelSize(kTileKeyPixelSize);
        keyLabel->setFont(keyFont);
        // A tool without a key keeps an empty line of the same height, so the
        // tiles of a row stay level.
        keyLabel->setMinimumHeight(keyLabel->fontMetrics().height());

        content->addWidget(nameLabel);
        content->addWidget(keyLabel);
        content->addStretch(1);

        tiles.insert(name, ToolTile { nameLabel, keyLabel });
        return button;
    };

    // The order the reader asked for: the join, the cut, the view, the turn, the
    // jump, then the session and the history; the help is the last group.
    Group join = addGroup(QStringLiteral("Join"), tr("Join"), true);
    Group cut = addGroup(QStringLiteral("Cut"), tr("Cut"), true);
    Group view = addGroup(QStringLiteral("View"), tr("View"), true);
    Group turn = addGroup(QStringLiteral("Turn"), tr("Turn"), true);
    Group page = addGroup(QStringLiteral("Page"), tr("Page"), true);
    Group session = addGroup(QStringLiteral("Session"), tr("Session"), true);
    Group selected = addGroup(QStringLiteral("Selected"), tr("Selected line"), true);
    Group history = addGroup(QStringLiteral("History"), tr("History"), true);

    // -------------------------------------------------------------- the page
    // The jump first, then the step: the two ways of moving, two cells each.
    navRow = page.body;
    navRow->setObjectName(QStringLiteral("webtoonNavRow"));
    goToButton = addButton(navRow, tr("Go to\u2026"), QStringLiteral("webtoonGoTo"),
                           tr("Go to another page of the converted comic"));
    stepSpinBox = new QSpinBox(navRow);
    stepSpinBox->setObjectName(QStringLiteral("webtoonStep"));
    stepSpinBox->setRange(1, 999);
    stepSpinBox->setValue(Configuration::getConfiguration().getWebtoonJumpStep());
    stepSpinBox->setPrefix(tr("Step "));
    stepSpinBox->setToolTip(tr("How many pages a step moves"));
    stepBackButton = addButton(navRow, QStringLiteral("\u2212"), QStringLiteral("webtoonStepBack"),
                               tr("Go back one step"));
    stepForwardButton = addButton(navRow, QStringLiteral("+"), QStringLiteral("webtoonStepForward"),
                                  tr("Go forward one step"));
    page.grid->addWidget(goToButton, 0, 0);
    page.grid->addWidget(stepSpinBox, 0, 1);
    page.grid->addWidget(stepBackButton, 1, 0);
    page.grid->addWidget(stepForwardButton, 1, 1);

    // The orientation is six short buttons, two per row: the labels are the whole
    // word in the tooltip, the arrow in the button. Reset puts the page upright
    // again, clearing both the rotation and the mirroring.
    orientationRow = turn.body;
    orientationRow->setObjectName(QStringLiteral("webtoonOrientationRow"));
    rotateLeftButton = addButton(orientationRow, QStringLiteral("\u21ba"), QStringLiteral("webtoonRotateLeft"),
                                 tr("Turn the page 90 degrees counter-clockwise"));
    rotateRightButton = addButton(orientationRow, QStringLiteral("\u21bb"), QStringLiteral("webtoonRotateRight"),
                                  tr("Turn the page 90 degrees clockwise"));
    rotate180Button = addButton(orientationRow, QStringLiteral("180\u00b0"), QStringLiteral("webtoonRotate180"),
                                tr("Turn the page upside down"));
    resetTransformButton = addButton(orientationRow, tr("Reset"), QStringLiteral("webtoonResetTransform"),
                                     tr("Put the page upright: clear its rotation and mirroring"));
    flipHorizontalButton = addButton(orientationRow, QStringLiteral("\u21c4"),
                                     QStringLiteral("webtoonFlipHorizontal"), tr("Mirror the page left to right"));
    flipVerticalButton = addButton(orientationRow, QStringLiteral("\u21c5"), QStringLiteral("webtoonFlipVertical"),
                                   tr("Mirror the page top to bottom"));
    turn.grid->addWidget(rotateLeftButton, 0, 0);
    turn.grid->addWidget(rotateRightButton, 0, 1);
    turn.grid->addWidget(rotate180Button, 1, 0);
    turn.grid->addWidget(resetTransformButton, 1, 1);
    turn.grid->addWidget(flipHorizontalButton, 2, 0);
    turn.grid->addWidget(flipVerticalButton, 2, 1);

    // A join is a page action: the two directions and the way back, two per row
    // with the odd one left alone on its row; the one the page cannot take is not
    // on screen at all.
    joinRow = join.body;
    joinRow->setObjectName(QStringLiteral("webtoonJoinRow"));
    joinPreviousButton = addButton(joinRow, tr("Join above"), QStringLiteral("webtoonJoinPrevious"),
                                   tr("Read this page as the rest of the one above it, even across a file"));
    joinNextButton = addButton(joinRow, tr("Join below"), QStringLiteral("webtoonJoinNext"),
                               tr("Read the page below as the rest of this one, even across a file"));
    // The way back from a join. It is the same `Cancel the join` entry whatever
    // holds the page together: the machine knows which mark to remove, and a
    // page that is not joined does not show it (`0053`).
    unjoinButton = addButton(joinRow, tr("Cancel the join"), QStringLiteral("webtoonUnjoin"),
                             tr("Take this page apart again where it was joined"));
    unjoinButton->hide();
    join.grid->addWidget(joinPreviousButton, 0, 0);
    join.grid->addWidget(joinNextButton, 0, 1);
    join.grid->addWidget(unjoinButton, 1, 0);

    // ------------------------------------------------ the cut, while browsing
    browseCutRow = cut.body;
    browseCutRow->setObjectName(QStringLiteral("webtoonCutRow"));
    manualCutTip = tr("Cut this page by hand: draw, move and turn off its cut lines");
    drawButton = addButton(browseCutRow, tr("Manual cut"), QStringLiteral("webtoonDrawLine"), manualCutTip);
    drawButton->setCheckable(true);
    showWholePageButton = addButton(browseCutRow, tr("Whole page"), QStringLiteral("webtoonShowWholePage"),
                                    tr("Show the original pages as a continuous strip, with the cut lines on them"));
    showWholePageButton->setCheckable(true);
    previewButton = addButton(browseCutRow, tr("Preview"), QStringLiteral("webtoonPreviewCut"),
                              tr("Show the sliced page with the cut drawn so far, without writing anything"));
    previewButton->setCheckable(true);
    restoreBandsButton = addButton(browseCutRow, tr("Restore"), QStringLiteral("webtoonRestoreBands"),
                                   tr("Bring back every band this page hides or drops"));
    restoreBandsButton->hide();
    cut.grid->addWidget(drawButton, 0, 0);
    cut.grid->addWidget(showWholePageButton, 0, 1);
    cut.grid->addWidget(previewButton, 1, 0);
    cut.grid->addWidget(restoreBandsButton, 1, 1);

    // ------------------------------------------------ the cut, while editing
    // The session replaces the browsing groups: saving is the only thing the
    // reader can do with the draft, and the three exits share two rows.
    sessionRow = session.body;
    sessionRow->setObjectName(QStringLiteral("webtoonSessionRow"));
    saveButton = addButton(sessionRow, tr("Save and stay"), QStringLiteral("webtoonSave"),
                           tr("Write the reader's lines and stay in the manual cut"));
    saveExitButton = addButton(sessionRow, tr("Save and exit"), QStringLiteral("webtoonSaveExit"),
                               tr("Write the reader's lines and leave the manual cut"));
    // The tile paints its labels, not the button: the emphasis has to reach them.
    if (const auto tile = tiles.constFind(QStringLiteral("webtoonSaveExit")); tile != tiles.constEnd()) {
        tile->name->setFont(boldFont(tile->name->font()));
        tile->key->setFont(boldFont(tile->key->font()));
    }
    cancelExitButton = addButton(sessionRow, tr("Discard"), QStringLiteral("webtoonCancelExit"),
                                 tr("Leave the manual cut and put back what this session changed, without saving"));
    session.grid->addWidget(saveButton, 0, 0);
    session.grid->addWidget(saveExitButton, 0, 1);
    session.grid->addWidget(cancelExitButton, 1, 0);
    sessionRow->hide();

    // One line, one action: the group appears only when the pointer has selected
    // a line, and it offers only what that kind of line can do.
    selectedLineRow = selected.body;
    selectedLineRow->setObjectName(QStringLiteral("webtoonSelectedRow"));
    selectedLineLabel = new QLabel(selectedLineRow);
    selectedLineLabel->setObjectName(QStringLiteral("webtoonSelectedLine"));
    selectedLineLabel->setWordWrap(false);
    enableLineButton = addButton(selectedLineRow, tr("Disable this cut"), QStringLiteral("webtoonEnableLine"),
                                 tr("Turn this machine cut off; the page keeps its own row"));
    deleteLineButton = addButton(selectedLineRow, tr("Delete this line"), QStringLiteral("webtoonDeleteLine"),
                                 tr("Remove this line of the reader's layer (Delete or Backspace)"));
    selected.grid->addWidget(selectedLineLabel, 0, 0, 1, 2);
    selected.grid->addWidget(enableLineButton, 1, 0);
    selected.grid->addWidget(deleteLineButton, 1, 1);
    selectedLineRow->hide();

    // ------------------------------------------------------ view and history
    // What is on screen in one group; the way back through what was done in the
    // next, with the steps themselves under the pair (X32).
    viewRow = view.body;
    viewRow->setObjectName(QStringLiteral("webtoonViewRow"));
    sourceButton = addButton(viewRow, tr("Original"), QStringLiteral("webtoonViewSource"),
                             tr("Show the whole source page, its automatic lines and the bands it hides"));
    sourceButton->setCheckable(true);
    slicedButton = addButton(viewRow, tr("Sliced"), QStringLiteral("webtoonViewSliced"),
                             tr("Show the page that was cut for reading"));
    slicedButton->setCheckable(true);
    slicedButton->setChecked(true);
    view.grid->addWidget(sourceButton, 0, 0);
    view.grid->addWidget(slicedButton, 0, 1);

    undoButton = addButton(history.body, tr("Undo"), QStringLiteral("webtoonUndo"),
                           tr("Go back one step of the reader's own cuts"));
    redoButton = addButton(history.body, tr("Redo"), QStringLiteral("webtoonRedo"),
                           tr("Bring back the step the last undo took away"));
    undoButton->hide();
    redoButton->hide();
    history.grid->addWidget(undoButton, 0, 0);
    history.grid->addWidget(redoButton, 0, 1);

    // The steps themselves, only when there is more than the page that was
    // opened: a list of one line is furniture.
    historyList = new QListWidget(history.body);
    historyList->setObjectName(QStringLiteral("webtoonHistoryList"));
    historyList->setMaximumHeight(90);
    historyList->setToolTip(tr("The reader's own cuts, one step per gesture"));
    historyList->hide();
    history.grid->addWidget(historyList, 1, 0, 1, 2);
    // Nothing has been done yet: the group earns its heading when there is a step
    // to walk or a list to jump through (X31).
    setGroupVisible(QStringLiteral("history"), false);

    layout->addStretch(1);

    // -------------------------------------------------------------- help
    // The last group: the reference the reader opens on purpose. It starts
    // closed (X32) and remembers whether it was left open.
    auto *helpRoot = new QWidget(content);
    helpRoot->setObjectName(QStringLiteral("webtoonHelpGroup"));
    auto *helpColumn = new QVBoxLayout(helpRoot);
    helpColumn->setContentsMargins(0, 0, 0, 0);
    helpColumn->setSpacing(4);
    helpHeader = new QPushButton(helpRoot);
    helpHeader->setObjectName(QStringLiteral("webtoonHelpHeader"));
    helpHeader->setText(tr("Help and notes"));
    helpHeader->setCheckable(true);
    helpHeader->setFlat(true);
    helpHeader->setProperty("groupHeader", true);
    helpHeader->setFixedHeight(24);
    helpHeader->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    helpHeader->setCursor(Qt::PointingHandCursor);
    helpScroll = new QScrollArea(helpRoot);
    helpScroll->setObjectName(QStringLiteral("webtoonHelpScroll"));
    helpScroll->setWidgetResizable(true);
    helpScroll->setFrameShape(QFrame::NoFrame);
    helpScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    helpScroll->setMaximumHeight(240);
    helpScroll->viewport()->setAutoFillBackground(false);
    helpScroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; }"));
    helpLabel = new QLabel(helpScroll);
    helpLabel->setProperty("muted", true);
    helpLabel->setObjectName(QStringLiteral("webtoonHelp"));
    helpLabel->setWordWrap(true);
    helpLabel->setTextFormat(Qt::RichText);
    // The reader quotes the panel in a bug report: the help is selected with the
    // mouse (or the keyboard after a click) and copied like any other text.
    helpLabel->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    helpLabel->setFocusPolicy(Qt::ClickFocus);
    helpLabel->setCursor(Qt::IBeamCursor);
    helpLabel->setText(tr(
            "<b>Browsing</b>: the page, the joins, the orientation and the jump work as before. "
            "The left strip is read-only here, but a click on it jumps: a page goes to its slice, and a "
            "hidden band (grey for the machine's, red for one you dropped) is shown for a moment. That look is "
            "not a page: the next turn lands on the slice below the band and the previous turn on the slice "
            "above it. Right-click a band there to hide "
            "or show it and open the manual cut on it.<br/>"
            "<b>Manual cut</b>: the middle keeps the sliced page you entered on, frozen. Click on the page "
            "to add a line at that row; click a line to select it, drag it to move it. The selected line is "
            "drawn with a light or dark casing and a handle at each end, so it reads on paper and on ink. "
            "Right-click the page for the session's menu: Save and stay, Save and exit and Discard, then "
            "the action of the line under the pointer, of the region (mark it compressed or shown) or of a "
            "compressed band (show it). Joining and turning are not offered while the page is frozen. "
            "The session is a draft: an edit changes the layer and the marks on the frozen page, and the new "
            "cut is laid out when you switch to the preview, the whole page or back, or save or leave the cut. "
            "Delete or Backspace removes the selected line; with no line selected it drops the region "
            "under the pointer. The bottom page flow stays closed while the manual cut is open. "
            "A slice that joins two files is cut band by band, each line on the file page of its band, and "
            "the junction between the two is marked with the page above and below. The first click after "
            "the window comes back only brings it forward. The manual cut keeps the page set you came from: started on the original "
            "pages it opens the editable original-page strip directly, and leaving the cut returns to the "
            "page set now shown.<br/>"
            "<b>History</b>: <i>Undo the last step</i> and <i>Redo the next step</i> walk the history of the "
            "page you are on (Ctrl+Z, Ctrl+Shift+Z or Ctrl+Y), and the history list jumps to any step. "
            "Browsing and the manual cut have one each: browsing undoes the book's gestures and saves the "
            "restored layer at once; the cut undoes only this session's steps, moves lines and marks on the "
            "page the session opened on, and never re-cuts or re-lays it out. A direct edit (a keep, a drop, "
            "an edge, a box, <i>Restore hidden bands</i>) keeps the frozen page too; its new cut arrives when "
            "the view is switched or the session ends. Back at the first step the book "
            "is as clean as it was opened. Saving the session makes it one step of the browsing history; "
            "discarding it leaves that history as it was.<br/>"
            "<b>Show the whole page</b>: <i>Whole page</i> switches the middle to a continuous strip of "
            "the book's file pages, with the cut layer on it; its label turns into <i>Only the current cut "
            "region</i> and takes you back to the sliced page. The strip is the reader's own: the pages touch, "
            "they read on the reader's background, and the left strip keeps following the slice. It is a "
            "look, not a reading preference: it opens for this session and the reader's own mode and "
            "rotation are put back when it closes, while its own fit and zoom are remembered. It is a strip "
            "because a joined slice spans two files: only a strip across the pages shows the join and both "
            "sides of it in one editable surface. It opens on the current cut, fitted so that one original "
            "page is whole, and a joined slice opens centred on the join. Adjusting a cut there \u2014 a line "
            "added, moved or deleted, a band compressed or restored, an undo \u2014 leaves it open where it is, "
            "and scrolling never moves the slice the session is on. Right-click a region and choose <i>Set as "
            "the current cut region</i> to make it the slice the panel and the strip name, and the one the "
            "sliced page comes back to; without a choice it comes back to the region the session opened on, or "
            "to the piece the last edge kept in view (a top edge keeps the lower piece, a bottom edge the upper "
            "one). Edits made here never scroll the strip. + / - and Ctrl+0 zoom its own strip; W, V and A set "
            "its own fit and never change the reading fit or zoom. Up, Down and the wheel scroll the pages "
            "continuously; Left and Right jump to the previous or next original page. While the strip is up "
            "the pages are always upright: a page you turned is shown as it was drawn, because a cut line is a "
            "row of that page. In the sliced page, Left and Right turn the slice and the middle follows, while "
            "Up, Down and the wheel scroll it.<br/>"
            "<b>Preview the current cut</b>: shows the sliced page with the cuts the draft has drawn so far, "
            "read-only: no marks, no lines to draw, nothing written. It opens on the current cut region and "
            "turns slices like the sliced page. The label turns into <i>Back to editing</i>; going back freezes "
            "the slice that was previewed, so the new cut becomes the page you edit. It is exclusive with the "
            "whole page and shares the cut sliced page's fit and width.<br/>"
            "<b>Each view keeps its own size</b>: ordinary page reading, the sliced pages of a webtoon, its "
            "original pages, the cut's sliced page and the cut's original page each remember their own fit "
            "and zoom. Changing one \u2014 W / V / A, + / -, Ctrl+0, Ctrl+wheel \u2014 never changes another, "
            "and the fit and zoom of ordinary page reading are not touched by any of them. Browsing the "
            "original pages and the cut's original page both use the reader's continuous strip and both "
            "follow W, V, A and the zoom keys. In the manual cut such a key never re-cuts the draft: on the "
            "sliced page it rescales the frozen page and keeps its rows; on the original page it changes that "
            "strip's own fit or zoom. The sizes are stored, so the next session opens on the ones you "
            "chose.<br/>"
            "<b>Restore hidden bands</b>: brings back every band this page hides or drops, in one step; the "
            "marks change on the frozen page, and the new cut is laid out when you switch the view or leave "
            "the cut.<br/>"
            "<b>Three kinds of line</b>: white is an automatic cut, grey is an automatic cut you disabled, "
            "light blue is your own line. The automatic table is never changed.<br/>"
            "<b>Original page</b>: shows the whole page, the automatic cuts and the bands they hid. "
            "Right-click a compressed band to bring it back. A joined page is one region: dropping or showing it "
            "acts on both of its file pages.<br/>"
            "<b>Left strip in the manual cut</b>: drag the top or bottom edge of the box to move that cut, "
            "drag the box to move both. Right-click a region to mark it compressed or shown. Each file page "
            "carries its number in the strip's right-hand slot, separated from its neighbours.<br/>"
            "<b>The window itself</b>: drag it by its title; its place follows the size of the reader window. "
            "<i>Reset panel position and size</i>, behind the gear, brings back the top-right place.<br/>"
            "<b>Saving</b>: manual cut is a draft. Save and stay writes it and stays; Save and exit "
            "writes it and leaves; Discard changes and exit puts back what the session changed and "
            "writes nothing. An edit keeps the view you are editing where it is; the new cut is laid out "
            "when you switch the view (the preview, the whole page or back) or save or leave. Ctrl+S does what "
            "the settings say, save and stay or save and exit. "
            "Escape leaves the cut, asking about unsaved changes first. Browsing is not available "
            "until one of the exits is used."));
    // A separate string so the paragraph above keeps its translation.
    helpLabel->setText(helpLabel->text() + QStringLiteral("<br/>") +
                       tr("<b>Joining and taking apart</b>: <i>Join above</i> / <i>Join below</i> put two pages "
                          "together, whether the machine cut them apart, folded them, or you drew the line "
                          "yourself. A joined page offers one <i>Cancel the join</i> entry, in this group and in "
                          "the View and right-click menus, whatever made the join. The machine's own answer is "
                          "only marked, never deleted, and joining it again uses the same buttons. A page the "
                          "machine left whole is split with a line in <i>Manual cut</i>."));
    // A look, not a page: the provisional cut while the book is still being
    // measured (H41, 0029).
    helpLabel->setText(helpLabel->text() + QStringLiteral("<br/>") +
                       tr("<b>While the book is measured</b>: the page on screen is cut from its own window, "
                          "with a few pages below it, before the formal table reaches it. That look is never "
                          "saved and editing waits for the formal cut; <i>Slice ahead while measuring</i> under "
                          "the gear chooses how many pages ahead it shows (0 waits for the formal cut)."));
    // What the key paragraph is appended to: the two sentences above are one
    // translated long text, and the key is a short one that changes alone.
    manualCutHelpBase = helpLabel->text();
    helpScroll->setWidget(helpLabel);
    helpColumn->addWidget(helpHeader);
    helpColumn->addWidget(helpScroll);
    layout->addWidget(helpRoot);

    bool helpOpen = false;
    if (QSettings *settings = YACReader::Panels::PanelLayoutStore::shared().settings()) {
        helpOpen = settings->value(QStringLiteral("panels/v1/fold/%1/help").arg(host->layoutId()), false).toBool();
    }
    {
        const QSignalBlocker blocker(helpHeader);
        helpHeader->setChecked(helpOpen);
    }
    helpHeader->setText((helpOpen ? QStringLiteral("\u25BE ") : QStringLiteral("\u25B8 ")) + tr("Help and notes"));
    helpScroll->setVisible(helpOpen);
    connect(helpHeader, &QPushButton::toggled, this, [this](bool open) {
        const int released = open || helpScroll == nullptr ? 0 : helpScroll->height() + 4;
        helpScroll->setVisible(open);
        helpHeader->setText((open ? QStringLiteral("\u25BE ") : QStringLiteral("\u25B8 ")) + tr("Help and notes"));
        if (QSettings *settings = YACReader::Panels::PanelLayoutStore::shared().settings()) {
            settings->setValue(QStringLiteral("panels/v1/fold/%1/help").arg(host->layoutId()), open);
        }
        if (host != nullptr) {
            host->updateGeometry();
        }
        fitWindow();
        if (!open && host != nullptr) {
            YACReader::Panels::ToolPanel *panel = host;
            QTimer::singleShot(0, panel, [panel, released] { panel->shrinkToContent(released); });
        }
    });

    connect(drawButton, &QPushButton::toggled, this, &WebtoonTools::drawLineToggled);
    connect(saveButton, &QPushButton::clicked, this, &WebtoonTools::saveRequested);
    connect(saveExitButton, &QPushButton::clicked, this, &WebtoonTools::saveExitRequested);
    connect(cancelExitButton, &QPushButton::clicked, this, &WebtoonTools::cancelExitRequested);
    connect(showWholePageButton, &QPushButton::toggled, this, &WebtoonTools::manualWholePageToggled);
    connect(previewButton, &QPushButton::toggled, this, &WebtoonTools::previewToggled);
    connect(restoreBandsButton, &QPushButton::clicked, this, &WebtoonTools::showWholePageRequested);
    connect(enableLineButton, &QPushButton::clicked, this, [this] { emit lineEnabledRequested(selectedLineDisabled); });
    connect(deleteLineButton, &QPushButton::clicked, this, &WebtoonTools::lineDeleteRequested);
    connect(joinPreviousButton, &QPushButton::clicked, this, &WebtoonTools::joinWithPreviousRequested);
    connect(joinNextButton, &QPushButton::clicked, this, &WebtoonTools::joinWithNextRequested);
    connect(unjoinButton, &QPushButton::clicked, this, &WebtoonTools::unjoinRequested);
    connect(goToButton, &QPushButton::clicked, this, &WebtoonTools::goToRequested);
    connect(rotateLeftButton, &QPushButton::clicked, this,
            [this] { emit pageTransformRequested(RotateCounterClockwise); });
    connect(rotateRightButton, &QPushButton::clicked, this, [this] { emit pageTransformRequested(RotateClockwise); });
    connect(rotate180Button, &QPushButton::clicked, this, [this] { emit pageTransformRequested(Rotate180); });
    connect(resetTransformButton, &QPushButton::clicked, this, [this] { emit pageTransformRequested(ResetTransform); });
    connect(flipHorizontalButton, &QPushButton::clicked, this, [this] { emit pageTransformRequested(FlipHorizontal); });
    connect(flipVerticalButton, &QPushButton::clicked, this, [this] { emit pageTransformRequested(FlipVertical); });
    connect(stepBackButton, &QPushButton::clicked, this, [this] { emit stepRequested(-stepSpinBox->value()); });
    connect(stepForwardButton, &QPushButton::clicked, this, [this] { emit stepRequested(stepSpinBox->value()); });
    connect(stepSpinBox, qOverload<int>(&QSpinBox::valueChanged), this, [](int step) {
        Configuration::getConfiguration().setWebtoonJumpStep(step);
    });
    connect(sourceButton, &QPushButton::clicked, this, [this](bool checked) {
        if (checked) {
            emit viewSourceChanged(true);
        } else {
            // A segmented control always has one side on.
            sourceButton->setChecked(false);
            slicedButton->setChecked(true);
        }
    });
    connect(slicedButton, &QPushButton::clicked, this, [this](bool checked) {
        if (checked) {
            emit viewSourceChanged(false);
        } else {
            sourceButton->setChecked(true);
        }
    });
    connect(undoButton, &QPushButton::clicked, this, &WebtoonTools::undoRequested);
    connect(redoButton, &QPushButton::clicked, this, &WebtoonTools::redoRequested);
    connect(historyList, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        emit historyStepRequested(historyList->row(item));
    });

    return content;
}

QWidget *WebtoonTools::buildSettingsContent(YACReader::Panels::ToolPanel *panel)
{
    Q_UNUSED(panel);

    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    backgroundButton = new QPushButton(tr("Empty band colours\u2026"), content);
    backgroundButton->setObjectName(QStringLiteral("webtoonBackground"));
    backgroundButton->setToolTip(tr("Choose which colours of empty band are kept on the page"));
    layout->addWidget(backgroundButton);
    connect(backgroundButton, &QPushButton::clicked, this, &WebtoonTools::backgroundRequested);

    resetPanelButton = new QPushButton(tr("Reset panel position and size"), content);
    resetPanelButton->setObjectName(QStringLiteral("webtoonPanelReset"));
    resetPanelButton->setToolTip(tr("Put the panel back at the top right and at the size its page needs"));
    layout->addWidget(resetPanelButton);
    connect(resetPanelButton, &QPushButton::clicked, this, [this] {
        // The old keys are cleared too: a reader who used the old panel must not
        // have its place adopted again on the next book.
        Configuration &configuration = Configuration::getConfiguration();
        configuration.setWebtoonPanelPositionFraction(QPointF(-1, -1));
        configuration.setWebtoonPanelSize(QSize());
        configuration.setWebtoonPanelSizeSet(false);
        if (host != nullptr) {
            host->resetPosition();
            host->resetSize();
        }
    });

    // The page a reader edits is long: positioning it must not take it away.
    // The two gestures that do that by accident are held while the manual cut is
    // open; Left/Right and the panel buttons remain the deliberate page turn
    // (W118).
    auto *cutNavigationHeader = new QLabel(tr("While the manual cut is open"), content);
    cutNavigationHeader->setFont(boldFont(cutNavigationHeader->font()));
    layout->addWidget(cutNavigationHeader);
    cutWheelScrollOnly = new QCheckBox(tr("The wheel only scrolls, never turns the page"), content);
    cutWheelScrollOnly->setObjectName(QStringLiteral("webtoonCutWheelScrollOnly"));
    cutWheelScrollOnly->setToolTip(tr("At the edge of the frozen page, keep scrolling instead of moving to the "
                                      "next or previous cut. Left and Right still turn the page."));
    cutWheelScrollOnly->setChecked(Configuration::getConfiguration().getWebtoonCutWheelScrollsOnly());
    layout->addWidget(cutWheelScrollOnly);
    cutArrowsScrollOnly = new QCheckBox(tr("Up and Down only scroll, never turn the page"), content);
    cutArrowsScrollOnly->setObjectName(QStringLiteral("webtoonCutArrowsScrollOnly"));
    cutArrowsScrollOnly->setToolTip(tr("Bare Up and Down scroll the frozen page even when they are also bound to "
                                       "the page turn. Left and Right still turn the page."));
    cutArrowsScrollOnly->setChecked(Configuration::getConfiguration().getWebtoonCutArrowsScrollOnly());
    layout->addWidget(cutArrowsScrollOnly);
    // While the book is being measured, the page on screen and a few pages
    // below it can be shown with a provisional cut from their own window; the
    // formal table takes over as soon as it reaches them (0 turns it off).
    auto *windowRow = new QHBoxLayout;
    auto *windowLabel = new QLabel(tr("Slice ahead while measuring"), content);
    windowLabel->setToolTip(tr("Show a display-only cut of this many pages ahead while the cut table is still "
                               "being measured; 0 shows the whole page until its cut is final"));
    viewWindowSpinBox = new QSpinBox(content);
    viewWindowSpinBox->setObjectName(QStringLiteral("webtoonViewWindowPages"));
    viewWindowSpinBox->setRange(0, 20);
    viewWindowSpinBox->setValue(Configuration::getConfiguration().getWebtoonViewWindowPages());
    viewWindowSpinBox->setToolTip(windowLabel->toolTip());
    windowRow->addWidget(windowLabel);
    windowRow->addWidget(viewWindowSpinBox);
    layout->addLayout(windowRow);
    connect(viewWindowSpinBox, qOverload<int>(&QSpinBox::valueChanged), this, [this](int pages) {
        Configuration::getConfiguration().setWebtoonViewWindowPages(pages);
        emit optionsChanged();
    });
    connect(cutWheelScrollOnly, &QCheckBox::toggled, this, [this](bool checked) {
        Configuration::getConfiguration().setWebtoonCutWheelScrollsOnly(checked);
        emit optionsChanged();
    });
    connect(cutArrowsScrollOnly, &QCheckBox::toggled, this, [this](bool checked) {
        Configuration::getConfiguration().setWebtoonCutArrowsScrollOnly(checked);
        emit optionsChanged();
    });

    rescanButton = new QPushButton(tr("Measure this comic again"), content);
    rescanButton->setObjectName(QStringLiteral("webtoonRescan"));
    rescanButton->setToolTip(tr("Forget the stored measurement of the open comic and measure it again"));
    layout->addWidget(rescanButton);
    connect(rescanButton, &QPushButton::clicked, this, &WebtoonTools::rescanRequested);

    // The walk over the rest of the book does not have to win over the page the
    // reader is working on: it is a background measurement whose only result is
    // an exact page number, and it resumes where it stopped (H37).
    auto *sweepHeader = new QLabel(tr("Background measurement"), content);
    sweepHeader->setFont(boldFont(sweepHeader->font()));
    layout->addWidget(sweepHeader);
    sweepPause = new QCheckBox(tr("Pause while I work"), content);
    sweepPause->setObjectName(QStringLiteral("webtoonSweepPause"));
    sweepPause->setToolTip(tr("Stop measuring the rest of the book until it is unticked; the page on screen and "
                              "its neighbours are still measured"));
    sweepPause->setChecked(Configuration::getConfiguration().getWebtoonSweepPaused());
    layout->addWidget(sweepPause);
    connect(sweepPause, &QCheckBox::toggled, this, [this](bool checked) {
        Configuration::getConfiguration().setWebtoonSweepPaused(checked);
        emit sweepPauseChanged(checked);
        emit optionsChanged();
    });

    exportButton = new QPushButton(tr("Export the cut table"), content);
    exportButton->setObjectName(QStringLiteral("webtoonExportCuts"));
    exportButton->setToolTip(tr("Write one line per page to the cache folder, saying which rule cut it there"));
    layout->addWidget(exportButton);
    connect(exportButton, &QPushButton::clicked, this, &WebtoonTools::exportCutsRequested);

    // The data a change to the cutting rule is tuned against: the reader's lines
    // and the machine's measurement of every page, in one file beside the comic.
    auto *datasetButton = new QPushButton(tr("Export the corrections and the measurement\u2026"), content);
    datasetButton->setObjectName(QStringLiteral("webtoonExportDataset"));
    datasetButton->setToolTip(tr("Write one object per file page, with the machine's empty bands and the "
                                 "corrections you made, next to the comic"));
    layout->addWidget(datasetButton);
    connect(datasetButton, &QPushButton::clicked, this, &WebtoonTools::exportDatasetRequested);

    auto *dataHeader = new QLabel(tr("Webtoon cut data"), content);
    dataHeader->setFont(boldFont(dataHeader->font()));
    layout->addWidget(dataHeader);
    dataDatabase = new QCheckBox(tr("Library database"), content);
    dataDatabase->setObjectName(QStringLiteral("webtoonDataDatabase"));
    dataDatabase->setChecked(Configuration::getConfiguration().getWebtoonDataDatabase());
    layout->addWidget(dataDatabase);
    dataSidecar = new QCheckBox(tr("Next to the comic file"), content);
    dataSidecar->setObjectName(QStringLiteral("webtoonDataSidecar"));
    dataSidecar->setChecked(Configuration::getConfiguration().getWebtoonDataSidecar());
    layout->addWidget(dataSidecar);
    dataMeasurement = new QCheckBox(tr("Also store the measurement"), content);
    dataMeasurement->setObjectName(QStringLiteral("webtoonDataMeasurement"));
    dataMeasurement->setChecked(Configuration::getConfiguration().getWebtoonDataMeasurement());
    layout->addWidget(dataMeasurement);
    // The measurement is the price of opening the book on another machine without
    // measuring it again: say how much it costs, so the box is not ticked blind.
    auto *dataMeasurementHint =
            new QLabel(tr("About 26 KB per file page (10 MB for a 400-page webtoon). The measurement lets "
                          "another machine open the book without measuring it again; the file gets much "
                          "bigger, and every save rewrites it."),
                       content);
    dataMeasurementHint->setObjectName(QStringLiteral("webtoonDataMeasurementHint"));
    dataMeasurementHint->setProperty("muted", true);
    dataMeasurementHint->setWordWrap(true);
    layout->addWidget(dataMeasurementHint);
    dataMeasurement->setToolTip(dataMeasurementHint->text());
    connect(dataDatabase, &QCheckBox::toggled, this, [this](bool checked) {
        if (!checked && !dataSidecar->isChecked()) {
            const QSignalBlocker blocker(dataDatabase);
            dataDatabase->setChecked(true);
            return;
        }
        Configuration::getConfiguration().setWebtoonDataStorage(checked, dataSidecar->isChecked());
        emit optionsChanged();
    });
    connect(dataSidecar, &QCheckBox::toggled, this, [this](bool checked) {
        if (!checked && !dataDatabase->isChecked()) {
            const QSignalBlocker blocker(dataSidecar);
            dataSidecar->setChecked(true);
            return;
        }
        Configuration::getConfiguration().setWebtoonDataStorage(dataDatabase->isChecked(), checked);
        emit optionsChanged();
    });
    connect(dataMeasurement, &QCheckBox::toggled, this, [](bool checked) {
        Configuration::getConfiguration().setWebtoonDataMeasurement(checked);
    });

    saveDataButton = new QPushButton(tr("Write the cut data now"), content);
    saveDataButton->setObjectName(QStringLiteral("webtoonSaveData"));
    layout->addWidget(saveDataButton);
    connect(saveDataButton, &QPushButton::clicked, this, &WebtoonTools::saveDataRequested);

    auto *fadeRow = new QWidget(content);
    auto *fadeLayout = new QHBoxLayout(fadeRow);
    fadeLayout->setContentsMargins(0, 0, 0, 0);
    fadeLayout->setSpacing(4);
    fadeCheckBox = new QCheckBox(tr("Fade"), fadeRow);
    fadeCheckBox->setChecked(Configuration::getConfiguration().getWebtoonPanelFade());
    fadeLayout->addWidget(fadeCheckBox);
    opacitySpinBox = new QDoubleSpinBox(fadeRow);
    opacitySpinBox->setRange(0.2, 1.0);
    opacitySpinBox->setSingleStep(0.05);
    opacitySpinBox->setDecimals(2);
    opacitySpinBox->setValue(Configuration::getConfiguration().getWebtoonPanelOpacity());
    fadeLayout->addWidget(opacitySpinBox, 1);
    layout->addWidget(fadeRow);
    connect(fadeCheckBox, &QCheckBox::toggled, this, [this](bool checked) {
        Configuration::getConfiguration().setWebtoonPanelFade(checked);
        applyFadeSettings();
    });
    connect(opacitySpinBox, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double value) {
        Configuration::getConfiguration().setWebtoonPanelOpacity(value);
        applyFadeSettings();
    });

    return content;
}

void WebtoonTools::applyFadeSettings()
{
    if (host == nullptr) {
        return;
    }
    Configuration &configuration = Configuration::getConfiguration();
    host->setFadeEnabled(configuration.getWebtoonPanelFade());
    host->setFadeOpacity(configuration.getWebtoonPanelOpacity());
}

void WebtoonTools::fitWindow()
{
    if (host == nullptr) {
        return;
    }
    host->ensureContentFits();
    // The window's own sum of its parts can be a few pixels short of the layout
    // that lays them out (spacings, frame). Ask the scroll area what is left over
    // and give the window that height, so a row is never behind a scroll for a
    // handful of pixels (X30, X36).
    auto *scroller = host->findChild<QScrollArea *>(QStringLiteral("toolPanelSections"));
    if (scroller == nullptr) {
        return;
    }
    const int missing = scroller->verticalScrollBar()->maximum();
    if (missing <= 0) {
        return;
    }
    int ceiling = host->height() + missing;
    if (QWidget *const parent = host->parentWidget()) {
        ceiling = qMin(ceiling, parent->height());
    }
    if (ceiling > host->height()) {
        host->resize(host->width(), ceiling);
    }
}

bool WebtoonTools::applyExplanation(const QString &text)
{
    if (explanationLabel == nullptr || explanationLabel->text() == text) {
        return false;
    }
    explanationLabel->setText(text);
    explanationLabel->setVisible(!text.isEmpty());
    return true;
}

void WebtoonTools::setStatus(const QString &stage, int measuredPages, int totalPages, int measuredContent,
                             int seamsMeasured, int seamsTotal, int virtualPages, const QString &progressNote,
                             int readPages, const QString &explanation)
{
    stageLabel->setText(stage);

    QString counts;
    if (totalPages > 0) {
        counts = tr("%1/%2 pages measured").arg(measuredPages).arg(totalPages);
    } else {
        counts = tr("Not measured yet");
    }
    if (measuredContent > 0) {
        counts += tr(" \u00b7 content %1").arg(measuredContent);
    }
    if (seamsTotal > 0) {
        counts += tr(" \u00b7 seams %1/%2").arg(seamsMeasured).arg(seamsTotal);
    }
    if (virtualPages > 0) {
        counts += tr(" \u00b7 %1 pages after conversion").arg(virtualPages);
    }
    // Once the whole book is measured the diagnostic counters say nothing the
    // reader needs: the page count is the one number that describes the book.
    if (totalPages > 0 && measuredPages >= totalPages && measuredContent >= totalPages &&
        (seamsTotal <= 0 || seamsMeasured >= seamsTotal)) {
        counts = virtualPages > 0 ? tr("%1 pages after conversion").arg(virtualPages)
                                  : tr("%1 pages").arg(totalPages);
    }
    // The second line only means something while there is work left: a finished
    // book says why the sweep stopped, and a paused one says who stopped it.
    if (!progressNote.isEmpty()) {
        counts += QLatin1Char('\n') + progressNote;
    }
    countsLabel->setText(counts);
    applyExplanation(explanation);
    // The status line is the one row of the panel that changes height while the
    // book is measured: the note and the explanation come and go. Give the height
    // back when they go, or a sweep that ended leaves the window too tall for its
    // rows (X36).
    if (host != nullptr) {
        host->shrinkToContent();
    }
    fitWindow();

    int percent = 0;
    if (readPages >= 0 && totalPages > 0) {
        // The file is still being read: the bar follows the pages that reached
        // the reader, not a measurement that storage already holds.
        percent = readPages * 1000 / totalPages;
    } else if (totalPages > 0 && measuredContent < totalPages) {
        percent = measuredContent * 1000 / totalPages;
    } else if (seamsTotal > 0 && seamsMeasured < seamsTotal) {
        percent = seamsMeasured * 1000 / seamsTotal;
    } else if (totalPages > 0) {
        percent = 1000;
    }
    progress->setValue(qBound(0, percent, 1000));
}

void WebtoonTools::setWaitExplanation(const QString &text)
{
    if (!applyExplanation(text)) {
        return;
    }
    if (host != nullptr) {
        host->shrinkToContent();
    }
    fitWindow();
}

void WebtoonTools::setKeptColours(int count)
{
    keptColours = count;
    if (backgroundButton != nullptr) {
        // The count goes in the tooltip: the button keeps the width of the
        // settings column whatever the number of colours is.
        backgroundButton->setText(tr("Empty band colours\u2026"));
        backgroundButton->setToolTip(count > 0 ? tr("%1 colours of empty band are kept; choose which ones").arg(count)
                                               : tr("Choose which colours of empty band are kept on the page"));
    }
}

void WebtoonTools::setUserLayer(int cuts, int removed, bool dirty)
{
    QString text = tr("%1 cuts \u00b7 %2 removed").arg(cuts).arg(removed);
    if (dirty) {
        text += tr(" \u00b7 Unsaved changes");
    }
    layerLabel->setText(text);
    layerLabel->setProperty("dirty", dirty);
    // A clean page with no marks has nothing to say: the line is not furniture.
    layerLabel->setVisible(cuts > 0 || removed > 0 || dirty);
    fitWindow();
    // Saving without leaving has nothing to do on a clean session; leaving still
    // does, so only the stay button follows the flag.
    if (saveButton != nullptr) {
        saveButton->setEnabled(dirty);
        saveButton->setToolTip(dirty ? tr("Write the reader's lines and stay in the manual cut")
                                     : tr("There is nothing to save in this session"));
    }
}

void WebtoonTools::setGroupVisible(const QString &id, bool visible)
{
    const auto it = groups.constFind(id);
    if (it == groups.constEnd()) {
        return;
    }
    it->root->setVisible(visible);
    it->body->setVisible(visible && it->header->isChecked());
}

void WebtoonTools::updateJoinGroupVisibility()
{
    // A session edits one frozen page: no join action can act while it is open.
    const bool any = (joinPreviousButton != nullptr && !joinPreviousButton->isHidden()) ||
            (joinNextButton != nullptr && !joinNextButton->isHidden()) ||
            (unjoinButton != nullptr && !unjoinButton->isHidden());
    setGroupVisible(QStringLiteral("join"), !drawingActive && any);
}

void WebtoonTools::setDrawingActive(bool active)
{
    drawingActive = active;
    if (drawButton != nullptr) {
        const QSignalBlocker blocker(drawButton);
        drawButton->setChecked(active);
    }
    // A session edits one frozen page: stepping away, joining and turning it are
    // not available, so their groups are not on screen. Saving is.
    setGroupVisible(QStringLiteral("page"), !active);
    setGroupVisible(QStringLiteral("turn"), !active);
    updateJoinGroupVisibility();
    setGroupVisible(QStringLiteral("cut"), !active);
    setGroupVisible(QStringLiteral("session"), active);
    if (!active) {
        setGroupVisible(QStringLiteral("selected"), false);
    }
    if (host != nullptr) {
        host->updateGeometry();
        host->updateFade();
    }
    fitWindow();
}

bool WebtoonTools::isDrawingActive() const
{
    return drawingActive;
}

void WebtoonTools::setSelectedLine(int row, bool automatic, bool disabled, bool user)
{
    if (selectedLineRow == nullptr || selectedLineLabel == nullptr) {
        return;
    }
    if (row <= 0 || (!automatic && !user)) {
        setGroupVisible(QStringLiteral("selected"), false);
        selectedLineDisabled = false;
        selectedLineIsUser = false;
        return;
    }
    selectedLineDisabled = disabled;
    selectedLineIsUser = user;
    selectedLineLabel->setText(tr("Selected line: row %1").arg(row));
    if (user) {
        enableLineButton->setVisible(false);
        deleteLineButton->setVisible(true);
        setTileName(QStringLiteral("webtoonDeleteLine"), tr("Delete this line"));
    } else {
        enableLineButton->setVisible(true);
        deleteLineButton->setVisible(false);
        setTileName(QStringLiteral("webtoonEnableLine"),
                    disabled ? tr("Use this cut again") : tr("Disable this cut"));
    }
    selectedLineRow->show();
    setGroupVisible(QStringLiteral("selected"), true);
    fitWindow();
}

void WebtoonTools::setViewSource(bool source)
{
    if (sourceButton != nullptr) {
        const QSignalBlocker sourceBlock(sourceButton);
        sourceButton->setChecked(source);
    }
    if (slicedButton != nullptr) {
        const QSignalBlocker slicedBlock(slicedButton);
        slicedButton->setChecked(!source);
    }
}

void WebtoonTools::setWholePage(bool whole)
{
    if (wholePage == whole) {
        return;
    }
    wholePage = whole;
    if (showWholePageButton == nullptr) {
        return;
    }
    const QSignalBlocker wholeBlock(showWholePageButton);
    showWholePageButton->setChecked(whole);
    // One switch, two directions: the label says what the click will do next.
    setTileName(QStringLiteral("webtoonShowWholePage"), whole ? tr("Current cut") : tr("Whole page"));
    showWholePageButton->setToolTip(
            whole ? tr("Return to the current sliced page")
                  : tr("Show the original pages as a continuous strip, with the cut lines on them"));
}

bool WebtoonTools::isWholePage() const
{
    return wholePage;
}

void WebtoonTools::setPreview(bool preview)
{
    if (this->preview == preview) {
        return;
    }
    this->preview = preview;
    if (previewButton == nullptr) {
        return;
    }
    const QSignalBlocker block(previewButton);
    previewButton->setChecked(preview);
    setTileName(QStringLiteral("webtoonPreviewCut"), preview ? tr("Back to page") : tr("Preview"));
    previewButton->setToolTip(preview ? tr("Return to the frozen page and its marks")
                                      : tr("Show the sliced page with the cut drawn so far, without writing anything"));
}

bool WebtoonTools::isPreview() const
{
    return preview;
}

void WebtoonTools::setHistory(const QStringList &steps, int current)
{
    if (historyList == nullptr) {
        return;
    }
    const QSignalBlocker blocker(historyList);
    historyList->clear();
    for (int step = 0; step < steps.size(); ++step) {
        const QString name = steps.at(step).isEmpty() ? tr("Opened") : steps.at(step);
        historyList->addItem(name);
    }
    if (current >= 0 && current < historyList->count()) {
        historyList->setCurrentRow(current);
    }
    // The active history's one pair: browsing walks the book's gestures, the
    // manual cut only the session's. A button with nowhere to go is not on
    // screen, and the list of steps appears only when there is more than the
    // page the session opened on.
    const bool canUndo = current > 0;
    const bool canRedo = current >= 0 && current + 1 < steps.size();
    if (undoButton != nullptr) {
        undoButton->setVisible(canUndo || canRedo);
        undoButton->setEnabled(canUndo);
    }
    if (redoButton != nullptr) {
        redoButton->setVisible(canUndo || canRedo);
        redoButton->setEnabled(canRedo);
    }
    historyList->setVisible(steps.size() > 1);
    setGroupVisible(QStringLiteral("history"), canUndo || canRedo || steps.size() > 1);
    fitWindow();
}

void WebtoonTools::setPageActions(bool joinPrevious, bool joinNext)
{
    // A page action the page cannot take is not shown: on the first page there is
    // no page above to join.
    if (joinPreviousButton != nullptr) {
        joinPreviousButton->setVisible(joinPrevious);
    }
    if (joinNextButton != nullptr) {
        joinNextButton->setVisible(joinNext);
    }
    updateJoinGroupVisibility();
    fitWindow();
}

void WebtoonTools::setUnjoinAction(UnjoinAction action)
{
    if (unjoinButton == nullptr) {
        return;
    }
    // One label for every kind of join: the reader only says "take it apart",
    // and the machine knows which mark to remove. A page that is not joined
    // shows no entry, so there is no restore state to learn (`0053`).
    unjoinButton->setVisible(action != UnjoinAction::None);
    if (action != UnjoinAction::None) {
        // The tile is the label pair, never the button: its own text would be
        // painted a second time over the name (X38).
        setTileName(QStringLiteral("webtoonUnjoin"), tr("Cancel the join"));
        unjoinButton->setToolTip(tr("Take this page apart at its join; the machine's own cutting is kept and "
                                    "the page can be joined again"));
    }
    updateJoinGroupVisibility();
    fitWindow();
}

void WebtoonTools::setManualCutKey(const QString &key)
{
    const auto tile = tiles.constFind(QStringLiteral("webtoonDrawLine"));
    if (tile != tiles.constEnd()) {
        tile->key->setText(key);
    }
    if (key == manualCutKey || drawButton == nullptr || helpLabel == nullptr) {
        return;
    }
    manualCutKey = key;
    // The tooltip keeps its translated sentence and only gains the key, which is
    // language neutral; the help gets one short sentence of its own instead of
    // making the long paragraph a new translation.
    drawButton->setToolTip(key.isEmpty() ? manualCutTip
                                         : manualCutTip + QStringLiteral(" (%1)").arg(key));
    helpLabel->setText(manualCutHelpBase + (key.isEmpty() ? QString() : QStringLiteral("<br/>") + tr("<b>Manual cut key</b>: %1").arg(key)));
}

void WebtoonTools::setKeyHints(const QHash<QString, QString> &keys)
{
    for (auto it = tiles.begin(); it != tiles.end(); ++it) {
        it->key->setText(keys.value(it.key()));
    }
    // The manual cut also names its key in the tooltip and in the help.
    setManualCutKey(keys.value(QStringLiteral("webtoonDrawLine")));
}

void WebtoonTools::setTileName(const QString &id, const QString &text)
{
    const auto it = tiles.constFind(id);
    if (it != tiles.constEnd()) {
        it->name->setText(text);
    }
}

void WebtoonTools::setRestoreAvailable(bool available)
{
    // The button brings back rows this page hides; a page that hides none has
    // nothing to restore.
    if (restoreBandsButton != nullptr) {
        restoreBandsButton->setVisible(available);
    }
    fitWindow();
}

void WebtoonTools::setLocation(const QVector<Webtoon::Slice> &bands, Webtoon::CutRule rule)
{
    if (locationLabel == nullptr) {
        return;
    }
    if (bands.isEmpty()) {
        locationLabel->setText(tr("Not cut yet: this page is shown whole until the pages around it are measured"));
        locationLabel->show();
        fitWindow();
        return;
    }
    QString ruleName;
    switch (rule) {
    case Webtoon::CutRule::Start:
        ruleName = tr("the first page");
        break;
    case Webtoon::CutRule::Gap:
        ruleName = tr("an empty band");
        break;
    case Webtoon::CutRule::Height:
        ruleName = tr("the page height limit");
        break;
    case Webtoon::CutRule::Seam:
        ruleName = tr("a file seam");
        break;
    case Webtoon::CutRule::Manual:
        ruleName = tr("a mark you placed");
        break;
    case Webtoon::CutRule::Dialogue:
        ruleName = tr("a dialogue frame");
        break;
    case Webtoon::CutRule::Balloon:
        ruleName = tr("the edge of a balloon");
        break;
    case Webtoon::CutRule::Aspect:
        ruleName = tr("the page aspect limit");
        break;
    case Webtoon::CutRule::HardBlank:
        ruleName = tr("a blank too thin to be measured");
        break;
    case Webtoon::CutRule::Grid:
        ruleName = tr("the fixed grid, before the page was measured");
        break;
    case Webtoon::CutRule::GapAudit:
        ruleName = tr("a blank the second measurement found");
        break;
    case Webtoon::CutRule::Gutter:
        ruleName = tr("the blank band between two pictures");
        break;
    case Webtoon::CutRule::Step:
        ruleName = tr("a line across the width");
        break;
    }
    const int firstPage = bands.first().sourcePage;
    const int lastPage = bands.last().sourcePage;
    QString text;
    if (firstPage == lastPage) {
        // The rows of the page, band by band. A page can hold two drawings of
        // the same file page — the blank between them was compressed away — and
        // that is not a join: saying "joined across 2 pages" sent the reader
        // looking for a join to cancel.
        QStringList rows;
        for (const Webtoon::Slice &band : std::as_const(bands)) {
            rows << QStringLiteral("%1\u2013%2").arg(band.top).arg(band.bottom);
        }
        text = tr("File page %1 \u00b7 rows %2 \u00b7 cut by %3")
                       .arg(firstPage + 1)
                       .arg(rows.join(QStringLiteral(" + ")))
                       .arg(ruleName);
        if (bands.size() > 1) {
            text += tr(" \u00b7 %1 drawings on this page").arg(bands.size());
        }
    } else {
        // Bands from either side of a file boundary: the page really is two files
        // joined, and each band says where it comes from.
        QStringList rows;
        int filePages = 1;
        for (int band = 0; band < bands.size(); ++band) {
            const Webtoon::Slice &slice = bands.at(band);
            rows << QStringLiteral("%1:%2\u2013%3").arg(slice.sourcePage + 1).arg(slice.top).arg(slice.bottom);
            if (band > 0 && slice.sourcePage != bands.at(band - 1).sourcePage) {
                ++filePages;
            }
        }
        text = tr("File pages %1\u2013%2 \u00b7 rows %3 \u00b7 cut by %4")
                       .arg(firstPage + 1)
                       .arg(lastPage + 1)
                       .arg(rows.join(QStringLiteral(", ")))
                       .arg(ruleName);
        text += tr(" \u00b7 joined across %1 file pages").arg(filePages);
    }
    locationLabel->setText(text);
    locationLabel->show();
    fitWindow();
}

void WebtoonTools::setNotice(const QString &text)
{
    if (noticeLabel == nullptr) {
        return;
    }
    noticeLabel->setText(text);
    noticeLabel->setVisible(!text.isEmpty());
    fitWindow();
}
