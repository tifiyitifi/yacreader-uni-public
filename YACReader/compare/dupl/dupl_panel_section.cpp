#include "dupl_panel_section.h"

#include "dupl_settings_dialog.h"
#include "wheel_guard.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFileInfo>
#include <QFont>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <initializer_list>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

// The dock is part of the window, not a dark strip over the artwork: the controls keep the
// theme's own colours, and only the two states that mean something get one of their own. The
// pale red of a mark and the amber of an out-of-date result are readable on either theme.
QString panelStyle()
{
    return QStringLiteral(
            "QLabel[role=\"hint\"] { color: palette(window-text); }"
            // The actions are pressed all the time, so they are drawn as buttons and not as a
            // column of words: a frame, a padding and a height a thumb can hit.
            "QWidget#duplPanelActions QToolButton {"
            "  border: 1px solid palette(mid);"
            "  border-radius: 4px;"
            "  padding: 3px 8px;"
            "  min-height: 28px;"
            "}"
            // The three mark tiles share one height with the tools at the top of the panel. The
            // constraint is on the contents, so the 1 px border of the rule above is added to
            // it: 44 + 2 is the 46 of a tool tile.
            "QWidget#duplPanelActions QToolButton[markTile=\"true\"] {"
            "  padding: 0;"
            "  min-height: 44px;"
            "  max-height: 44px;"
            "}"
            "QWidget#duplPanelActions QToolButton[markTile=\"true\"]:checked {"
            "  background: palette(mid);"
            "  border-color: palette(highlight);"
            "}"
            // The analysis is the same tile, with the name of the action on top and what the
            // last run found under it.
            "QWidget#duplPanelActions QToolButton[analysisTile=\"true\"] {"
            "  padding: 0;"
            "  min-height: 44px;"
            "  max-height: 44px;"
            "}"
            "QWidget#duplPanelActions QToolButton:hover { border-color: palette(highlight); }"
            "QWidget#duplPanelActions QToolButton:pressed { background: palette(midlight); }"
            // The merge is the only action that writes a file: a full row, taller than the
            // rest, with two lines of its own inside.
            "QWidget#duplPanelActions QToolButton[mergeTile=\"true\"] {"
            "  min-height: 58px;"
            "  max-height: 58px;"
            "  padding: 0;"
            "}");
}

// The amber of an out-of-date result: the saturated one is right on a dark panel, and it nearly
// disappears on a light one, where the same message needs a darker amber.
QColor staleColor(const QPalette &palette)
{
    return palette.color(QPalette::Window).lightness() < 128 ? QColor(QStringLiteral("#f2b11c"))
                                                             : QColor(QStringLiteral("#8a5a00"));
}

// A scroll area that asks for the height of its content: QScrollArea itself reports a fixed
// default, which would make the settings as short as that default and cut them instead of
// sizing itself to them. The splitter above can still take that room away; the scrollbars
// then take over.
class SettingsScroll : public QScrollArea
{
public:
    using QScrollArea::QScrollArea;

    QSize sizeHint() const override
    {
        const QWidget *content = widget();
        if (content == nullptr)
            return QScrollArea::sizeHint();

        const QSize inner = content->sizeHint();
        const int frame = frameWidth() * 2;
        // No strip reserved for the scrollbar: when it is needed it takes its width from the
        // viewport, and the controls give that width up instead of leaving a gap on every
        // panel that fits.
        return QSize(inner.width() + frame, inner.height() + frame);
    }

    QSize minimumSizeHint() const override
    {
        const QSize hint = sizeHint();
        // The scrollbar and two rows are always worth showing, even when the window is made
        // shorter than the column.
        return QSize(hint.width(), 56);
    }
};

QToolButton *makeButton(QWidget *parent, const QString &objectName, const QString &text,
                        const QString &tooltip, int height)
{
    auto *button = new QToolButton(parent);
    button->setObjectName(objectName);
    button->setText(text);
    button->setToolTip(tooltip);
    button->setFocusPolicy(Qt::NoFocus);
    button->setCursor(Qt::PointingHandCursor);
    button->setAutoRaise(false);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    button->setMinimumWidth(34);
    // The hand of a reader, not a mouse pointer over a 20 px link: every action of the panel
    // is at least 36 px tall.
    button->setFixedHeight(qMax(36, height));
    return button;
}

QLabel *makeFieldLabel(QWidget *parent, const QString &text)
{
    auto *label = new QLabel(text, parent);
    label->setFocusPolicy(Qt::NoFocus);
    label->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    return label;
}

// A row of the one-column form: the name on the left, the control on the right. The control
// keeps its natural width instead of stretching, so a spin box does not become a line.
QHBoxLayout *makeFieldRow(QWidget *parent, const QString &text, QWidget *control)
{
    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
    row->addWidget(makeFieldLabel(parent, text), 0, Qt::AlignVCenter);
    row->addStretch(1);
    row->addWidget(control, 0, Qt::AlignVCenter);
    return row;
}

// A spin box that only changes when the user is done with it: with keyboard tracking on, every
// digit typed starts a new value, and the red boxes would be recomputed for each of them.
template<typename Spin>
Spin *makeSpin(QWidget *parent, int minimum, int maximum)
{
    auto *spin = new Spin(parent);
    spin->setRange(minimum, maximum);
    spin->setKeyboardTracking(false);
    spin->setMinimumWidth(70);
    return spin;
}

// The glyph of a mark tile: what the button does to the pair, drawn as line art so it follows
// the theme and stays sharp on a high-density screen. The pages are the same two rectangles in
// every icon; the cross says deletion, the check says keeping, and the line under the pair says
// the mark covers the whole book.
enum class MarkGlyph {
    Left,
    Right,
    Both,
    SaveLeft,
    SaveRight,
    SaveBoth,
    WholeLeft,
    WholeRight,
    WholeBoth
};

QPixmap markPixmap(MarkGlyph glyph, const QPalette &palette)
{
    constexpr int side = 24;
    QPixmap pixmap(side * 2, side * 2);
    pixmap.setDevicePixelRatio(2.0);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    // The same colour the two lines of the tile are written in.
    const QColor color = palette.color(QPalette::WindowText);
    painter.setPen(QPen(color, 1.5));
    painter.setBrush(Qt::NoBrush);

    const QRectF leftPage(2.5, 4.0, 8.0, 13.0);
    const QRectF rightPage(13.5, 4.0, 8.0, 13.0);
    const auto cross = [&painter](const QRectF &rect) {
        const QRectF inner = rect.adjusted(1.5, 1.5, -1.5, -1.5);
        painter.drawLine(inner.topLeft(), inner.bottomRight());
        painter.drawLine(inner.bottomLeft(), inner.topRight());
    };
    const auto check = [&painter](const QRectF &rect) {
        const QRectF inner = rect.adjusted(1.2, 1.2, -1.2, -1.2);
        QPainterPath path;
        path.moveTo(inner.left() + inner.width() * 0.10, inner.top() + inner.height() * 0.55);
        path.lineTo(inner.left() + inner.width() * 0.42, inner.top() + inner.height() * 0.86);
        path.lineTo(inner.left() + inner.width() * 0.92, inner.top() + inner.height() * 0.18);
        painter.drawPath(path);
    };
    const bool whole = glyph == MarkGlyph::WholeLeft || glyph == MarkGlyph::WholeRight || glyph == MarkGlyph::WholeBoth;

    if (glyph != MarkGlyph::Left && glyph != MarkGlyph::Right && glyph != MarkGlyph::Both)
        painter.drawRect(leftPage);
    if (glyph != MarkGlyph::Left && glyph != MarkGlyph::Right && glyph != MarkGlyph::Both)
        painter.drawRect(rightPage);

    switch (glyph) {
    case MarkGlyph::Left:
        painter.drawRect(leftPage);
        painter.drawRect(rightPage);
        cross(leftPage);
        break;
    case MarkGlyph::Right:
        painter.drawRect(leftPage);
        painter.drawRect(rightPage);
        cross(rightPage);
        break;
    case MarkGlyph::Both:
        painter.drawRect(leftPage);
        painter.drawRect(rightPage);
        cross(leftPage);
        cross(rightPage);
        break;
    case MarkGlyph::SaveLeft:
        check(leftPage);
        break;
    case MarkGlyph::SaveRight:
        check(rightPage);
        break;
    case MarkGlyph::SaveBoth:
        check(leftPage);
        check(rightPage);
        break;
    case MarkGlyph::WholeLeft:
        check(leftPage);
        break;
    case MarkGlyph::WholeRight:
        check(rightPage);
        break;
    case MarkGlyph::WholeBoth:
        check(leftPage);
        check(rightPage);
        break;
    }

    if (whole) {
        // A shelf under the two books: a page mark acts on the open page, a whole-book mark on
        // every page of the book.
        painter.drawLine(QPointF(4.5, 20.5), QPointF(20.5, 20.5));
        painter.drawLine(QPointF(4.5, 22.5), QPointF(20.5, 22.5));
    }

    return pixmap;
}

// One mark action, as a tile of the same size and shape as the four tools at the top of the
// panel: the drawing of what it does on top, the key that runs it under it in a smaller,
// quieter line. The two lines are labels of their own, so the key can be dimmer than the icon
// and both take their colour from the palette role of the moment instead of a style sheet.
QToolButton *makeMarkTile(QWidget *parent, const QString &objectName, MarkGlyph glyph,
                          const QString &key, const QString &tooltip)
{
    auto *button = new QToolButton(parent);
    button->setObjectName(objectName);
    button->setProperty("markTile", true);
    // Kept for a theme switch: the icon is painted from the palette and has to be drawn again.
    button->setProperty("markGlyph", int(glyph));
    button->setCheckable(true);
    button->setToolTip(tooltip);
    // A tile of the keypad: its half of the panel wide, one height for all of them.
    button->setMinimumSize(56, 46);
    button->setFixedHeight(46);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    button->setFocusPolicy(Qt::NoFocus);
    button->setCursor(Qt::PointingHandCursor);

    auto *content = new QVBoxLayout(button);
    content->setContentsMargins(4, 4, 4, 4);
    content->setSpacing(0);
    content->addStretch(1);

    auto *iconLabel = new QLabel(button);
    iconLabel->setObjectName(objectName + QStringLiteral("Icon"));
    iconLabel->setAlignment(Qt::AlignCenter);
    iconLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    iconLabel->setFocusPolicy(Qt::NoFocus);
    iconLabel->setPixmap(markPixmap(glyph, button->palette()));

    auto *keyLabel = new QLabel(key, button);
    keyLabel->setObjectName(objectName + QStringLiteral("Key"));
    keyLabel->setForegroundRole(QPalette::WindowText);
    keyLabel->setAlignment(Qt::AlignCenter);
    keyLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    keyLabel->setFocusPolicy(Qt::NoFocus);
    QFont keyFont = keyLabel->font();
    keyFont.setPixelSize(10);
    keyLabel->setFont(keyFont);

    content->addWidget(iconLabel);
    content->addWidget(keyLabel);
    content->addStretch(1);

    return button;
}

}

PanelSection::PanelSection(QSettings *store, QWidget *parent)
    : QWidget(parent), store(store)
{
    setObjectName(QStringLiteral("duplPanelSection"));
    setStyleSheet(panelStyle());
    buildUi();
}

void PanelSection::buildUi()
{
    rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    // The fixed head of the panel: what it is, and the way to the other side of the pages.
    // Everything else scrolls under it. It is framed like the blocks below, because it is one
    // block of the panel among others, and the frame is what makes that visible.
    toolsGroup = new QGroupBox(this);
    toolsGroup->setObjectName(QStringLiteral("duplToolsGroup"));
    toolsGroupLayout = new QVBoxLayout(toolsGroup);
    toolsGroupLayout->setContentsMargins(4, 4, 4, 4);
    toolsGroupLayout->setSpacing(0);

    auto *header = new QWidget(toolsGroup);
    header->setObjectName(QStringLiteral("duplPanelHeader"));
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(8, 6, 8, 6);
    headerLayout->setSpacing(6);
    auto *title = new QLabel(tr("Duplicate pages"), header);
    title->setObjectName(QStringLiteral("duplPanelTitle"));
    title->setFocusPolicy(Qt::NoFocus);
    headerLayout->addWidget(title);
    headerLayout->addStretch(1);

    settingsButton = new QToolButton(header);
    settingsButton->setObjectName(QStringLiteral("duplPanelSettingsButton"));
    settingsButton->setText(QStringLiteral("\u2699"));
    settingsButton->setToolTip(tr("Comparison settings"));
    settingsButton->setAutoRaise(true);
    settingsButton->setFocusPolicy(Qt::NoFocus);
    settingsButton->setCursor(Qt::PointingHandCursor);
    connect(settingsButton, &QToolButton::clicked, this, &PanelSection::openSettingsDialog);
    headerLayout->addWidget(settingsButton);

    sideButton = new QToolButton(header);
    sideButton->setObjectName(QStringLiteral("duplPanelSide"));
    sideButton->setAutoRaise(true);
    sideButton->setFocusPolicy(Qt::NoFocus);
    sideButton->setCursor(Qt::PointingHandCursor);
    connect(sideButton, &QToolButton::clicked, this, &PanelSection::sideChangeRequested);
    headerLayout->addWidget(sideButton);
    toolsGroupLayout->addWidget(header);
    rootLayout->addWidget(toolsGroup);
    setPanelOnLeft(false);

    // The tools of the comparison are the first fixed row under the title. The window hands
    // them over after it has built the panel; until then the row does not exist.

    // Everything of the differences, of the list, of the actions and of the groups, in one
    // column that scrolls when the panel is made shorter than its content. Nothing of it is
    // pinned under the tools: a fixed half over a scrolling one is what cut the last rows off
    // as soon as the panel was short.
    auto *content = new QWidget;
    content->setObjectName(QStringLiteral("duplPanelSettings"));
    contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 2, 0);
    contentLayout->setSpacing(6);
    // The differences first, then how the list is shown, then the actions on the table, then
    // the groups themselves: the section is read from the top, like the pages it describes.
    buildHighlightGroup(contentLayout);
    buildResultsGroup(contentLayout);
    contentLayout->addWidget(buildActionArea());
    buildGroupsHeader(contentLayout);
    // The groups are added by their builder; a trailing stretch keeps them at the top when the
    // scroll area is given more room than they need.
    contentLayout->addStretch(1);

    settingsScroll = new SettingsScroll(this);
    settingsScroll->setObjectName(QStringLiteral("duplPanelSettingsScroll"));
    settingsScroll->setWidgetResizable(true);
    settingsScroll->setFrameShape(QFrame::NoFrame);
    settingsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    settingsScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    settingsScroll->setWidget(content);
    auto *wheelGuard = new WheelGuard(content);
    wheelGuard->watch(content);

    rootLayout->addWidget(settingsScroll);

    writeControls();
    updateSummary();
    updateMarkButtons();
}

void PanelSection::setToolsWidget(QWidget *tools)
{
    if (tools == nullptr || toolsGroupLayout == nullptr)
        return;

    // Inside the frame of the head, under its title: the tools are the first thing of the
    // panel, and they belong with it.
    toolsGroupLayout->addWidget(tools);
}

QWidget *PanelSection::buildActionArea()
{
    // The analysis, the marks and the merge are one block, framed like the two groups above
    // and the group table below: they are what the user does with the pairs, as opposed to
    // what the pairs are.
    auto *group = new QGroupBox(this);
    group->setObjectName(QStringLiteral("duplActionsGroup"));
    auto *groupLayout = new QVBoxLayout(group);
    groupLayout->setContentsMargins(4, 4, 4, 4);
    groupLayout->setSpacing(0);

    auto *area = new QWidget(group);
    area->setObjectName(QStringLiteral("duplPanelActions"));
    auto *layout = new QVBoxLayout(area);
    layout->setContentsMargins(6, 0, 6, 0);
    layout->setSpacing(4);

    // The run: start it, say what it is doing, stop it. It is a tile of the size of the tools
    // at the top of the panel: the name of the action on top, and what the last run found
    // under it. The button mirrors the window's action, so the menu entry, the key (there is
    // none) and this tile never disagree.
    auto *analysisRow = new QHBoxLayout;
    analysisRow->setContentsMargins(0, 0, 0, 0);
    analysisRow->setSpacing(4);

    analyzeButton = new QToolButton(area);
    analyzeButton->setObjectName(QStringLiteral("duplPanelAnalyze"));
    analyzeButton->setProperty("analysisTile", true);
    analyzeButton->setToolTip(tr("Compare the pages of both books now"));
    analyzeButton->setMinimumSize(56, 46);
    analyzeButton->setFixedHeight(46);
    analyzeButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    analyzeButton->setFocusPolicy(Qt::NoFocus);
    analyzeButton->setCursor(Qt::PointingHandCursor);
    connect(analyzeButton, &QToolButton::clicked, this, [this] {
        if (analyzeAction != nullptr)
            analyzeAction->trigger();
    });

    auto *analyzeContent = new QVBoxLayout(analyzeButton);
    analyzeContent->setContentsMargins(6, 4, 6, 4);
    analyzeContent->setSpacing(0);
    analyzeContent->addStretch(1);

    analyzeName = new QLabel(analyzeButton);
    analyzeName->setObjectName(QStringLiteral("duplPanelAnalyzeName"));
    analyzeName->setForegroundRole(QPalette::WindowText);
    analyzeName->setAlignment(Qt::AlignCenter);
    analyzeName->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    analyzeName->setFocusPolicy(Qt::NoFocus);
    QFont analyzeFont = analyzeName->font();
    analyzeFont.setPixelSize(12);
    analyzeName->setFont(analyzeFont);

    // What the run found, in the quieter line of the tile: the same line the actions used to
    // sit beside, so the counts and the progress are in the same place, one row lower.
    summary = new QLabel(analyzeButton);
    summary->setObjectName(QStringLiteral("duplPanelSummary"));
    summary->setForegroundRole(QPalette::WindowText);
    summary->setAlignment(Qt::AlignCenter);
    summary->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    summary->setFocusPolicy(Qt::NoFocus);
    QFont summaryFont = summary->font();
    summaryFont.setPixelSize(10);
    summary->setFont(summaryFont);

    analyzeContent->addWidget(analyzeName);
    analyzeContent->addWidget(summary);
    analyzeContent->addStretch(1);
    analysisRow->addWidget(analyzeButton, 1);

    cancelButton = makeButton(area, QStringLiteral("duplPanelCancel"), QStringLiteral("\u2715"),
                              tr("Stop the analysis"), 24);
    cancelButton->hide();
    connect(cancelButton, &QToolButton::clicked, this, &PanelSection::cancelRequested);
    analysisRow->addWidget(cancelButton, 0, Qt::AlignVCenter);
    layout->addLayout(analysisRow);

    // A detection parameter was changed after the last run: the pairs are still the ones of
    // the old settings, and this line says so until the run is asked for again.
    staleNotice = new QLabel(area);
    staleNotice->setObjectName(QStringLiteral("duplPanelStale"));
    staleNotice->setFocusPolicy(Qt::NoFocus);
    staleNotice->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    staleNotice->setWordWrap(true);
    staleNotice->setText(tr("The settings changed \u00b7 \u27f3 runs the analysis again"));
    staleNotice->hide();
    updateStaleColor();
    layout->addWidget(staleNotice);

    // What the two pages on screen are to each other lives in the Differences group, with the
    // other facts about them: it is the same question, and the mark actions below do not have
    // to make room for a line of text that changes with every page turn.

    // The mark actions of AntiDupl's results panel: three rows of three tiles, top to bottom
    // `7` `8` `9` for the whole books, `4` `5` `6` for keeping the pages, `1` `2` `3` for
    // deleting them. Each row shares the width of the panel and no cell stays empty. The page
    // keys act on the pair selected in the results table, or on the pages on screen when no row
    // is chosen; the whole-book keys act on the left and right books. A tile stays pressed while
    // its target carries its mark.
    saveWholeLeftButton = makeMarkTile(area, QStringLiteral("duplMarkSaveWholeLeft"), MarkGlyph::WholeLeft,
                                       QStringLiteral("7"),
                                       tr("Mark the whole left comic to keep (7); press again to clear its keeps"));
    saveWholeRightButton = makeMarkTile(area, QStringLiteral("duplMarkSaveWholeRight"), MarkGlyph::WholeRight,
                                        QStringLiteral("8"),
                                        tr("Mark the whole right comic to keep (8); press again to clear its keeps"));
    saveWholeBothButton = makeMarkTile(area, QStringLiteral("duplMarkSaveWholeBoth"), MarkGlyph::WholeBoth,
                                       QStringLiteral("9"),
                                       tr("Mark both whole comics to keep (9); press again to clear their keeps"));

    saveLeftButton = makeMarkTile(area, QStringLiteral("duplMarkSaveLeft"), MarkGlyph::SaveLeft,
                                  QStringLiteral("4"),
                                  tr("Mark the left page to keep (4); press again to clear the mark"));
    saveRightButton = makeMarkTile(area, QStringLiteral("duplMarkSaveRight"), MarkGlyph::SaveRight,
                                   QStringLiteral("5"),
                                   tr("Mark the right page to keep (5); press again to clear the mark"));
    saveBothButton = makeMarkTile(area, QStringLiteral("duplMarkSaveBoth"), MarkGlyph::SaveBoth,
                                  QStringLiteral("6"),
                                  tr("Mark both pages to keep (6); press again to clear the marks"));

    deleteLeftButton = makeMarkTile(area, QStringLiteral("duplMarkDeleteLeft"), MarkGlyph::Left,
                                    QStringLiteral("1"),
                                    tr("Mark the left page for deletion (1); press again to keep it"));
    deleteRightButton = makeMarkTile(area, QStringLiteral("duplMarkDeleteRight"), MarkGlyph::Right,
                                     QStringLiteral("2"),
                                     tr("Mark the right page for deletion (2); press again to keep it"));
    deleteBothButton = makeMarkTile(area, QStringLiteral("duplMarkDeleteBoth"), MarkGlyph::Both,
                                    QStringLiteral("3"),
                                    tr("Mark both pages for deletion (3); press again to keep them"));

    const auto addTileRow = [&layout](QToolButton *first, QToolButton *second, QToolButton *third) {
        auto *row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(6);
        row->addWidget(first, 1);
        row->addWidget(second, 1);
        row->addWidget(third, 1);
        layout->addLayout(row);
    };
    addTileRow(saveWholeLeftButton, saveWholeRightButton, saveWholeBothButton);
    addTileRow(saveLeftButton, saveRightButton, saveBothButton);
    addTileRow(deleteLeftButton, deleteRightButton, deleteBothButton);

    connect(saveWholeLeftButton, &QToolButton::clicked, this, [this] { emit markRequested(MarkAction::SaveWholeLeft); });
    connect(saveWholeRightButton, &QToolButton::clicked, this, [this] { emit markRequested(MarkAction::SaveWholeRight); });
    connect(saveWholeBothButton, &QToolButton::clicked, this, [this] { emit markRequested(MarkAction::SaveWholeBoth); });
    connect(saveLeftButton, &QToolButton::clicked, this, [this] { emit markRequested(MarkAction::SaveLeft); });
    connect(saveRightButton, &QToolButton::clicked, this, [this] { emit markRequested(MarkAction::SaveRight); });
    connect(saveBothButton, &QToolButton::clicked, this, [this] { emit markRequested(MarkAction::SaveBoth); });
    connect(deleteLeftButton, &QToolButton::clicked, this, [this] { emit markRequested(MarkAction::DeleteLeft); });
    connect(deleteRightButton, &QToolButton::clicked, this, [this] { emit markRequested(MarkAction::DeleteRight); });
    connect(deleteBothButton, &QToolButton::clicked, this, [this] { emit markRequested(MarkAction::DeleteBoth); });

    auto *historyRow = new QHBoxLayout;
    historyRow->setContentsMargins(0, 0, 0, 0);
    historyRow->setSpacing(4);
    undoButton = makeButton(area, QStringLiteral("duplMarkUndo"), tr("\u21b6 Undo"),
                            tr("Undo the last mark"), 36);
    redoButton = makeButton(area, QStringLiteral("duplMarkRedo"), tr("\u21b7 Redo"),
                            tr("Redo the last mark"), 36);
    connect(undoButton, &QToolButton::clicked, this, &PanelSection::undoRequested);
    connect(redoButton, &QToolButton::clicked, this, &PanelSection::redoRequested);
    historyRow->addWidget(undoButton, 1);
    historyRow->addWidget(redoButton, 1);
    layout->addLayout(historyRow);

    // The export is the one action that writes files, so it gets a row of its own and a face
    // that says what it will do instead of a one-word label.
    exportButton = new QToolButton(area);
    exportButton->setObjectName(QStringLiteral("duplExport"));
    exportButton->setProperty("mergeTile", true);
    exportButton->setToolTip(tr("Choose one merged archive or two separate archives, and export only the pages "
                                "marked to keep or every page not marked for deletion. Each archive has its own "
                                "folder and file name."));
    exportButton->setFocusPolicy(Qt::NoFocus);
    exportButton->setCursor(Qt::PointingHandCursor);
    exportButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    // The row is the width of the panel: QToolButton keeps its size hint otherwise.
    exportButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    exportButton->setFixedHeight(60);
    auto *exportLayout = new QVBoxLayout(exportButton);
    exportLayout->setContentsMargins(8, 5, 8, 5);
    exportLayout->setSpacing(1);
    auto *exportTitle = new QLabel(tr("Export marked pages"), exportButton);
    exportTitle->setObjectName(QStringLiteral("duplExportTitle"));
    exportTitle->setAlignment(Qt::AlignCenter);
    exportTitle->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    exportTitle->setFocusPolicy(Qt::NoFocus);
    QFont exportFont = exportTitle->font();
    exportFont.setPixelSize(11);
    exportTitle->setFont(exportFont);
    auto *exportHint = new QLabel(tr("One archive or two \u00b7 one folder and file name each"), exportButton);
    exportHint->setObjectName(QStringLiteral("duplExportHint"));
    exportHint->setProperty("role", QStringLiteral("hint"));
    exportHint->setAlignment(Qt::AlignCenter);
    // The panel can be narrower than this one-line hint; wrap it inside the tile instead of
    // cutting the ends off.
    exportHint->setWordWrap(true);
    exportHint->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    exportHint->setFocusPolicy(Qt::NoFocus);
    QFont hintFont = exportHint->font();
    hintFont.setPixelSize(9);
    exportHint->setFont(hintFont);
    exportLayout->addWidget(exportTitle);
    exportLayout->addWidget(exportHint);
    connect(exportButton, &QToolButton::clicked, this, &PanelSection::exportRequested);
    layout->addWidget(exportButton);

    // Under the merge: the export it last wrote, and the way to its folder. The line is quiet
    // until there is a file, but the button is usable as soon as both panes have a comic: the
    // folder the new file would go to can be opened before the merge, and the window asks
    // which folder to use when the two comics live apart.
    mergedHint = new QLabel(area);
    mergedHint->setObjectName(QStringLiteral("duplMergedHint"));
    mergedHint->setProperty("role", QStringLiteral("hint"));
    mergedHint->setFocusPolicy(Qt::NoFocus);
    mergedHint->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    mergedHint->setWordWrap(true);
    mergedHint->hide();
    layout->addWidget(mergedHint);

    openMergedButton = makeButton(area, QStringLiteral("duplOpenMerged"), tr("Open export folder"),
                                  tr("Open the folder the new comic would be written to"), 36);
    openMergedButton->setEnabled(false);
    connect(openMergedButton, &QToolButton::clicked, this, &PanelSection::exportLocationRequested);
    layout->addWidget(openMergedButton);

    // The actions go with the table they act on: the whole block sits in the scrolling column
    // right above the groups, and this only keeps it at its natural height.
    area->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    groupLayout->addWidget(area);
    return group;
}

void PanelSection::buildHighlightGroup(QVBoxLayout *layout)
{
    auto *group = new QGroupBox(tr("Differences"), this);
    group->setObjectName(QStringLiteral("duplHighlightGroup"));
    auto *rows = new QVBoxLayout(group);
    rows->setContentsMargins(8, 8, 8, 6);
    rows->setSpacing(4);

    // What the two pages on screen are to each other. The results table lists the pages of
    // the run, not the page the reader stopped at: without this line a page that the detection
    // did not pair looks exactly like a page with nothing to show.
    pairState = new QLabel(group);
    pairState->setObjectName(QStringLiteral("duplPanelPairState"));
    pairState->setFocusPolicy(Qt::NoFocus);
    pairState->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    pairState->setWordWrap(true);
    pairState->hide();
    rows->addWidget(pairState);

    highlightEnabled = new QCheckBox(tr("Draw the red boxes"), group);
    highlightEnabled->setObjectName(QStringLiteral("duplHighlightEnabled"));
    highlightEnabled->setToolTip(tr("Mark the places where the two pages differ"));
    rows->addWidget(highlightEnabled);

    highlightSensitivity = makeSpin<QSpinBox>(group, 0, 100);
    highlightSensitivity->setObjectName(QStringLiteral("duplHighlightSensitivity"));
    highlightSensitivity->setToolTip(tr("Lower shows fewer differences, higher shows fainter ones"));
    rows->addLayout(makeFieldRow(group, tr("Sensitivity"), highlightSensitivity));

    maxBoxes = makeSpin<QSpinBox>(group, 1, 200);
    maxBoxes->setObjectName(QStringLiteral("duplMaxBoxes"));
    maxBoxes->setSuffix(tr(" boxes"));
    maxBoxes->setToolTip(tr("The loudest areas are kept when there are more than this"));
    rows->addLayout(makeFieldRow(group, tr("Most"), maxBoxes));

    layout->addWidget(group);

    // The switch only changes what is drawn from the pairs that are already known: it is a
    // view, like the list mode, and does not turn the profile into Custom.
    connect(highlightEnabled, &QCheckBox::toggled, this, [this](bool) { readDisplayOptions(); });
    connect(highlightSensitivity, &QSpinBox::valueChanged, this, [this](int) { readControls(false); });
    connect(maxBoxes, &QSpinBox::valueChanged, this, [this](int) { readControls(false); });
}

void PanelSection::buildResultsGroup(QVBoxLayout *layout)
{
    auto *group = new QGroupBox(tr("List"), this);
    group->setObjectName(QStringLiteral("duplResultsGroup"));
    auto *rows = new QVBoxLayout(group);
    rows->setContentsMargins(8, 8, 8, 6);
    rows->setSpacing(4);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);

    viewMode = new QComboBox(group);
    viewMode->addItem(tr("All pairs"));
    viewMode->addItem(tr("One page each"));
    viewMode->setToolTip(tr("All pairs lists every match; one page each keeps the closest pair of "
                            "every page"));
    viewMode->setObjectName(QStringLiteral("duplViewMode"));
    viewMode->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    viewMode->setMinimumWidth(70);
    row->addWidget(makeFieldLabel(group, tr("Show")), 0, Qt::AlignVCenter);
    row->addWidget(viewMode, 1);
    row->addStretch(1);
    rows->addLayout(row);

    layout->addWidget(group);

    // The list is a view of the pairs of one run: switching it costs nothing, is not a
    // parameter of the analysis, and does not turn the chosen profile into Custom.
    connect(viewMode, &QComboBox::currentIndexChanged, this, [this](int) { readViewMode(); });
}

void PanelSection::buildGroupsHeader(QVBoxLayout *layout)
{
    // The group table is the last thing of the panel, and the last framed block: the header
    // names it and spells the two keys that walk it, the table under it lists the pairs of
    // every group.
    groupsGroup = new QGroupBox(this);
    groupsGroup->setObjectName(QStringLiteral("duplGroupsGroup"));
    groupsLayout = new QVBoxLayout(groupsGroup);
    groupsLayout->setContentsMargins(4, 4, 4, 4);
    groupsLayout->setSpacing(4);

    auto *header = new QWidget(groupsGroup);
    header->setObjectName(QStringLiteral("duplGroupsHeader"));
    auto *row = new QHBoxLayout(header);
    row->setContentsMargins(8, 6, 8, 2);
    row->setSpacing(6);

    auto *title = new QLabel(tr("Groups"), header);
    title->setObjectName(QStringLiteral("duplGroupsTitle"));
    title->setFocusPolicy(Qt::NoFocus);
    row->addWidget(title);

    auto *hint = new QLabel(tr("\u2191/\u2193: groups"), header);
    hint->setObjectName(QStringLiteral("duplGroupsHint"));
    hint->setProperty("role", QStringLiteral("hint"));
    hint->setFocusPolicy(Qt::NoFocus);
    hint->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    // The hint is short enough to fit beside the title even in a narrow panel, and the stretch
    // of the row gives it the room when there is more.
    hint->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    row->addWidget(hint, 1);

    groupsLayout->addWidget(header);
    groupsTabs = new QTabWidget(groupsGroup);
    groupsTabs->setObjectName(QStringLiteral("duplGroupsTabs"));
    groupsTabs->setFocusPolicy(Qt::NoFocus);
    groupsTabs->setDocumentMode(true);
    groupsLayout->addWidget(groupsTabs);
    layout->addWidget(groupsGroup);
}

void PanelSection::setAnalyzeAction(QAction *action)
{
    analyzeAction = action;
    if (action == nullptr)
        return;

    const auto refresh = [this] {
        // The glyph and the name of the action on the first line of the tile: one place to
        // start a run, and it says what it does without waiting for a tooltip.
        if (analyzeName != nullptr)
            analyzeName->setText(QStringLiteral("\u27f3  ") + analyzeAction->text());
        analyzeButton->setEnabled(analyzeAction->isEnabled());
        analyzeButton->setToolTip(analyzeAction->toolTip().isEmpty() ? analyzeAction->text()
                                                                     : analyzeAction->toolTip());
    };
    refresh();
    connect(action, &QAction::changed, this, refresh);
}

void PanelSection::setSettings(const Settings &settings)
{
    current = settings;
    current.clamp();
    writeControls();
}

void PanelSection::setRunning(bool running)
{
    this->running = running;
    if (running)
        decoded = 0;
    cancelButton->setVisible(running);
    updateSummary();
}

void PanelSection::setProgress(int decoded, int totalPages)
{
    this->decoded = decoded;
    this->totalPages = totalPages;
    updateSummary();
}

void PanelSection::setRows(const QVector<PanelRow> &rows, ViewMode viewMode, int skippedPages,
                           bool stale, int deletedPages, int savedPages)
{
    this->rows = rows;
    lastViewMode = viewMode;
    this->skipped = skippedPages;
    this->deletedPages = deletedPages;
    this->savedPages = savedPages;
    hasResult = true;
    setStale(stale);
    updateSummary();
}

void PanelSection::clearResult()
{
    const bool hadResult = hasResult || !rows.isEmpty();
    rows.clear();
    skipped = 0;
    deletedPages = 0;
    savedPages = 0;
    hasResult = false;
    setExportEnabled(false);
    setStale(false);
    if (hadResult) {
        updateSummary();
    }
}

void PanelSection::setNotice(const QString &notice)
{
    if (this->notice == notice)
        return;

    this->notice = notice;
    updateSummary();
}

void PanelSection::setExportedFiles(const QStringList &paths)
{
    if (exportedPaths == paths)
        return;

    exportedPaths = paths;
    updateMergedFile();
}

void PanelSection::setExportFolderAvailable(bool available)
{
    if (exportFolderAvailable == available)
        return;

    exportFolderAvailable = available;
    updateMergedFile();
}

void PanelSection::updateMergedFile()
{
    if (mergedHint == nullptr || openMergedButton == nullptr)
        return;

    if (exportedPaths.isEmpty()) {
        if (exportFolderAvailable) {
            // No export yet, but the folder the new files would go to exists even now. The line
            // says so without pretending there is a file; the window resolves which folder it
            // is, and asks when the two comics are not together.
            mergedHint->setText(tr("Not exported yet: the folder of the new files can be opened"));
            mergedHint->show();
            openMergedButton->setEnabled(true);
            openMergedButton->setToolTip(tr("Open the folder the new files would be written to; "
                                            "when the two comics are in different folders, the reader asks which one"));
        } else {
            mergedHint->clear();
            mergedHint->hide();
            openMergedButton->setEnabled(false);
            openMergedButton->setToolTip(tr("Both panes need a comic: the folder of the export follows them"));
        }
        return;
    }

    QStringList present;
    QStringList missing;
    bool anyFolder = false;
    for (const QString &path : exportedPaths) {
        const QFileInfo file(path);
        if (file.exists())
            present.append(file.fileName());
        else
            missing.append(file.fileName());
        anyFolder = anyFolder || file.absoluteDir().exists();
    }

    if (missing.isEmpty()) {
        mergedHint->setText(tr("Exported: %1").arg(present.join(QStringLiteral(", "))));
        openMergedButton->setEnabled(true);
        openMergedButton->setToolTip(present.size() == 1
                                             ? tr("Show %1 in its folder").arg(present.first())
                                             : tr("Open the folder of the exported files"));
    } else {
        // A file was moved or deleted after the export: the folder is still worth opening, and
        // the line says why the file itself will not be selected.
        mergedHint->setText(tr("The exported file is gone: %1").arg(missing.join(QStringLiteral(", "))));
        openMergedButton->setEnabled(anyFolder);
        openMergedButton->setToolTip(tr("Open the folder the exported files were written to"));
    }
    mergedHint->show();
}

void PanelSection::setStale(bool stale)
{
    if (this->stale == stale)
        return;

    this->stale = stale;
    staleNotice->setVisible(stale);
    updateSummary();
}

void PanelSection::openSettingsDialog()
{
    const CompareKeysLayout keysBefore = ShortcutsManager::getShortcutsManager().compareKeysLayout();
    SettingsDialog dialog(current, keysBefore, autoAnalyseFromLibrary, this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    // The dialog owns the detection, the pen and the profile. How the pairs are shown and
    // whether the boxes are drawn are views, not parameters of what a pair is: the panel keeps
    // them. The compare keys are the dialog's too: they are not a detection value.
    const CompareKeysLayout keysAfter = dialog.compareKeysLayout();
    Settings chosen = dialog.settings();
    chosen.viewMode = current.viewMode;
    chosen.highlightEnabled = current.highlightEnabled;

    const bool detectionChanged = !sameDetection(current, chosen);
    current = chosen;
    current.clamp();
    // A profile whose parameters did not actually move stays that profile; anything else is
    // the user's own tuning.
    current.preset = current.preset != Preset::Custom && matchesPreset(current, current.preset)
            ? current.preset
            : Preset::Custom;

    writeControls();
    // Only a parameter that decides what a pair is makes the last run out of date; the pen
    // and the red boxes are redrawn from the pairs that are already known.
    emit settingsChanged(current, detectionChanged);

    if (keysAfter != keysBefore)
        emit compareKeysChanged(keysAfter);

    const bool autoAnalyseAfter = dialog.autoAnalyseFromLibraryEnabled();
    if (autoAnalyseAfter != autoAnalyseFromLibrary) {
        autoAnalyseFromLibrary = autoAnalyseAfter;
        emit autoAnalyseChanged(autoAnalyseAfter);
    }
}

void PanelSection::setAutoAnalyseFromLibrary(bool enabled)
{
    autoAnalyseFromLibrary = enabled;
}

void PanelSection::setPanelOnLeft(bool onLeft)
{
    if (sideButton == nullptr)
        return;

    // The glyph points at the side the panel is on, and the tooltip says where the click takes
    // it: an arrow into the window would be a guess.
    sideButton->setText(onLeft ? QStringLiteral("\u21e4") : QStringLiteral("\u21e5"));
    sideButton->setToolTip(onLeft ? tr("Move the panel to the right of the pages")
                                  : tr("Move the panel to the left of the pages"));
}

void PanelSection::setResultsView(QWidget *view)
{
    if (view == nullptr || view == resultsView || groupsLayout == nullptr)
        return;

    resultsView = view;
    // In the groups frame, under its header: the table is one tab beside the merge preview.
    groupsTabs->addTab(view, tr("Pairs"));
}

void PanelSection::setMergePreviewView(QWidget *view)
{
    if (view == nullptr || view == mergePreviewView || groupsTabs == nullptr)
        return;

    mergePreviewView = view;
    groupsTabs->addTab(view, tr("Merge preview"));
}

void PanelSection::setPairState(const QString &text)
{
    if (pairState == nullptr)
        return;

    pairState->setText(text);
    pairState->setVisible(!text.isEmpty());
}

void PanelSection::changeEvent(QEvent *event)
{
    // The mark icons are line art in the button text colour, painted once: a theme switch
    // changes the palette under them, and without this the four tiles keep the old colour. The
    // amber of the stale notice is chosen from the theme for the same reason.
    if (event->type() == QEvent::PaletteChange) {
        refreshMarkIcons();
        updateStaleColor();
    }

    QWidget::changeEvent(event);
}

void PanelSection::updateStaleColor()
{
    if (staleNotice == nullptr)
        return;

    QPalette noticePalette = staleNotice->palette();
    noticePalette.setColor(QPalette::WindowText, staleColor(palette()));
    staleNotice->setPalette(noticePalette);
}

void PanelSection::refreshMarkIcons()
{
    for (QToolButton *button : { saveWholeLeftButton, saveWholeRightButton, saveWholeBothButton,
                                 saveLeftButton, saveRightButton, saveBothButton,
                                 deleteLeftButton, deleteRightButton, deleteBothButton }) {
        if (button == nullptr)
            continue;

        auto *iconLabel = button->findChild<QLabel *>(button->objectName() + QStringLiteral("Icon"));
        if (iconLabel == nullptr)
            continue;

        const auto glyph = MarkGlyph(button->property("markGlyph").toInt());
        iconLabel->setPixmap(markPixmap(glyph, button->palette()));
    }
}

void PanelSection::setMarkStates(bool canMark,
                                 bool leftDeleted, bool rightDeleted, bool bothDeleted,
                                 bool leftSaved, bool rightSaved, bool bothSaved,
                                 bool leftWholeSaved, bool rightWholeSaved, bool bothWholeSaved,
                                 bool canUndo, bool canRedo)
{
    if (markEnabled == canMark && undoEnabled == canUndo && redoEnabled == canRedo && this->leftMarked == leftDeleted && this->rightMarked == rightDeleted && this->bothMarked == bothDeleted && this->leftSaved == leftSaved && this->rightSaved == rightSaved && this->bothSaved == bothSaved && this->leftWholeSaved == leftWholeSaved && this->rightWholeSaved == rightWholeSaved && this->bothWholeSaved == bothWholeSaved) {
        return;
    }

    markEnabled = canMark;
    undoEnabled = canUndo;
    redoEnabled = canRedo;
    this->leftMarked = leftDeleted;
    this->rightMarked = rightDeleted;
    this->bothMarked = bothDeleted;
    this->leftSaved = leftSaved;
    this->rightSaved = rightSaved;
    this->bothSaved = bothSaved;
    this->leftWholeSaved = leftWholeSaved;
    this->rightWholeSaved = rightWholeSaved;
    this->bothWholeSaved = bothWholeSaved;
    updateMarkButtons();
}

void PanelSection::setExportEnabled(bool enabled)
{
    if (exportEnabled == enabled)
        return;

    exportEnabled = enabled;
    if (exportButton != nullptr)
        exportButton->setEnabled(exportEnabled);
}

int PanelSection::visiblePairCount() const
{
    if (lastViewMode == ViewMode::Greedy) {
        int locked = 0;
        for (const PanelRow &row : rows) {
            if (row.locked)
                ++locked;
        }
        return locked;
    }

    return int(rows.size());
}

void PanelSection::updateMarkButtons()
{
    const auto setTile = [this](QToolButton *button, bool marked) {
        if (button == nullptr)
            return;
        button->setEnabled(markEnabled);
        const QSignalBlocker blocker(button);
        button->setChecked(markEnabled && marked);
    };

    setTile(deleteLeftButton, leftMarked);
    setTile(deleteRightButton, rightMarked);
    setTile(deleteBothButton, bothMarked);
    setTile(saveLeftButton, leftSaved);
    setTile(saveRightButton, rightSaved);
    setTile(saveBothButton, bothSaved);
    setTile(saveWholeLeftButton, leftWholeSaved);
    setTile(saveWholeRightButton, rightWholeSaved);
    setTile(saveWholeBothButton, bothWholeSaved);

    // The export needs both books and at least one page that is not deleted, not a run behind
    // them: the window owns that rule and tells the tile through setExportEnabled().
    if (exportButton != nullptr)
        exportButton->setEnabled(exportEnabled);
    // The history of the marks belongs to the window: each arrow follows its stack.
    if (undoButton != nullptr)
        undoButton->setEnabled(undoEnabled);
    if (redoButton != nullptr)
        redoButton->setEnabled(redoEnabled);
}

void PanelSection::updateSummary()
{
    // The line sits in the small half of the analysis tile, so it can be clipped in a narrow
    // panel; the tooltip always has the whole of it.
    const auto setSummary = [this](const QString &text) {
        summary->setText(text);
        summary->setToolTip(text);
    };

    if (!notice.isEmpty()) {
        setSummary(notice);
        return;
    }

    if (running) {
        setSummary(tr("Analysing %1/%2").arg(decoded).arg(totalPages));
        return;
    }

    if (!hasResult) {
        // The pages are already on the row of the tools; this line is about the analysis.
        setSummary(tr("Not analysed"));
        return;
    }

    const int pairs = visiblePairCount();
    QString text = pairs == 1 ? tr("1 pair") : tr("%1 pairs").arg(pairs);
    if (skipped > 0)
        text += QStringLiteral("  \u00b7  ") + tr("%1 skipped").arg(skipped);
    if (deletedPages > 0)
        text += QStringLiteral("  \u00b7  ") + tr("%1 to delete").arg(deletedPages);
    if (savedPages > 0)
        text += QStringLiteral("  \u00b7  ") + tr("%1 to keep").arg(savedPages);
    if (stale)
        text += QStringLiteral("  \u00b7  ") + tr("out of date");

    setSummary(text);
}

void PanelSection::writeControls()
{
    updating = true;

    highlightEnabled->setChecked(current.highlightEnabled);
    highlightSensitivity->setValue(current.highlightSensitivity);
    maxBoxes->setValue(current.maxBoxes);

    viewMode->setCurrentIndex(current.viewMode == ViewMode::Greedy ? 1 : 0);

    updateEnabledState();

    updating = false;
}

void PanelSection::updateEnabledState()
{
    // The values only mean something while the boxes are drawn.
    highlightSensitivity->setEnabled(current.highlightEnabled);
    maxBoxes->setEnabled(current.highlightEnabled);
}

void PanelSection::readControls(bool detection)
{
    if (updating)
        return;

    current.highlightSensitivity = highlightSensitivity->value();
    current.maxBoxes = maxBoxes->value();

    // A red-box value moved by hand is no longer one of the fixed profiles. The list view mode
    // is deliberately not among them: it only changes how known pairs are shown, so it goes
    // through readViewMode() instead.
    current.preset = Preset::Custom;

    current.clamp();
    // The clamp may have moved a value the user typed: show what was really stored.
    writeControls();

    emit settingsChanged(current, detection);
}

void PanelSection::readDisplayOptions()
{
    if (updating)
        return;

    current.highlightEnabled = highlightEnabled->isChecked();

    // Drawing the boxes is a view of the pairs that are known, not a parameter of the
    // detection: the profile and the pairs stay as they are.
    updateEnabledState();
    emit settingsChanged(current, false);
}

void PanelSection::readViewMode()
{
    if (updating)
        return;

    current.viewMode = viewMode->currentIndex() == 1 ? ViewMode::Greedy : ViewMode::Full;
    // The pairs of the last run are unchanged, and so is the profile.
    emit settingsChanged(current, false);
}

}
}
}
