#include "compare_tools_panel.h"

#include <QAction>
#include <QCheckBox>
#include <QFont>
#include <QGridLayout>
#include <QKeySequence>
#include <QLabel>
#include <QSignalBlocker>
#include <QStringList>
#include <QToolButton>
#include <QVBoxLayout>

namespace YACReader {
namespace Compare {

namespace {

// The four tools are tiles with the name on top and the key under it, like the strip they
// come from. The two columns share the width of the panel, so a tile is as wide as its half
// and only its height is fixed: a row of four fixed squares in a wide column leaves a stripe
// of empty panel on both sides of the tools and on neither side of anything else.
constexpr int toolMinWidth = 56;
constexpr int toolHeight = 46;

// The key that runs an action, short enough for the tile. It is read from the action, so a
// rebound key shows here like it does in the menu. A tool with no key says nothing on that
// line: the em dash it used to show read as a missing value rather than as "no shortcut".
QString shortcutHint(const QAction *action)
{
    if (action == nullptr || action->shortcut().isEmpty()) {
        return { };
    }

    QString text = action->shortcut().toString(QKeySequence::NativeText);
    // Shift+P fits; a longer chord (Ctrl+Shift+P) is written with the initials of the
    // modifiers so it does not spill out of the tile.
    if (text.size() > 8) {
        QStringList parts = text.split(QLatin1Char('+'));
        for (int i = 0; i + 1 < parts.size(); ++i) {
            parts[i] = parts[i].left(1).toUpper();
        }
        text = parts.join(QLatin1Char('+'));
    }

    return text;
}

QString tooltipFor(const QAction *action)
{
    if (action == nullptr) {
        return { };
    }

    QString tooltip = action->toolTip().isEmpty() ? action->text() : action->toolTip();
    const QString key = action->shortcut().toString(QKeySequence::NativeText);
    if (!key.isEmpty()) {
        tooltip = QStringLiteral("%1 (%2)").arg(tooltip, key);
    }
    return tooltip;
}

}

CompareToolsPanel::CompareToolsPanel(QAction *linkAction, QAction *swapAction,
                                     QAction *switchAction, QAction *exitAction, QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("compareTools"));
    // The tiles are part of the side column now, not a dark strip over the artwork, and they
    // follow the theme like every other control. Only the frame is drawn here: the two lines of
    // text take their colours from palette roles (see updateTileColors()), because a colour
    // resolved from `palette()` inside a style sheet is fixed when the sheet is polished and
    // would keep the text of the palette the window started with.
    setStyleSheet(QStringLiteral(
            "#compareTools QToolButton {"
            "  border: 1px solid palette(mid);"
            "  border-radius: 4px;"
            "  padding: 0;"
            "}"
            "#compareTools QToolButton:hover { border-color: palette(highlight); }"
            "#compareTools QToolButton:pressed { background: palette(midlight); }"
            "#compareTools QToolButton:checked { background: palette(highlight); }"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 2, 6, 4);
    layout->setSpacing(4);

    // One grid for the whole top of the panel: the page of each pane on its first row, the four
    // tools under it. The labels are centred over the tile they describe and the two columns
    // share the width, so the tools line up with the actions and the marks below them instead
    // of floating in the middle of the column.
    toolsGrid = new QGridLayout;
    toolsGrid->setContentsMargins(0, 0, 0, 0);
    toolsGrid->setHorizontalSpacing(6);
    toolsGrid->setVerticalSpacing(6);
    toolsGrid->setColumnStretch(0, 1);
    toolsGrid->setColumnStretch(1, 1);
    layout->addLayout(toolsGrid);

    leftLabel = new QLabel(this);
    leftLabel->setObjectName(QStringLiteral("compareToolsLeftPage"));
    leftLabel->setContentsMargins(2, 0, 2, 0);
    leftLabel->setFocusPolicy(Qt::NoFocus);
    leftLabel->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
    toolsGrid->addWidget(leftLabel, 0, 0);

    rightLabel = new QLabel(this);
    rightLabel->setObjectName(QStringLiteral("compareToolsRightPage"));
    rightLabel->setContentsMargins(2, 0, 2, 0);
    rightLabel->setFocusPolicy(Qt::NoFocus);
    rightLabel->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
    toolsGrid->addWidget(rightLabel, 0, 1);

    // Second and third rows: the four tools, as a 2 x 2 keypad rather than a long line of text.
    // The last two tiles are named by setKeyLayout(): the comparison can be left with the key
    // that opened it, or with a key of its own.
    addToolButton(linkAction, tr("Link"), QStringLiteral("compareToolsLink"));
    addToolButton(swapAction, tr("Swap"), QStringLiteral("compareToolsSwap"));
    addToolButton(switchAction, tr("Switch"), QStringLiteral("compareToolsSwitch"));
    addToolButton(exitAction, tr("Exit"), QStringLiteral("compareToolsExit"));

    // Deleting a comic is the one command of a pane that can end the comparison by itself.
    // The switch sits under the keypad, where the work of the two panes is, and is a mirror of
    // the window's stored choice like the tiles are mirrors of its actions.
    leaveOnDeleteBox = new QCheckBox(tr("Leave after a delete"), this);
    leaveOnDeleteBox->setObjectName(QStringLiteral("compareLeaveOnDelete"));
    leaveOnDeleteBox->setToolTip(tr("Deleting either comic closes the comparison and keeps the comic that is left"));
    // The panel is not a keyboard place: clicking a tool must leave the keys on the page.
    leaveOnDeleteBox->setFocusPolicy(Qt::NoFocus);
    connect(leaveOnDeleteBox, &QCheckBox::toggled, this, &CompareToolsPanel::leaveOnDeleteChanged);
    layout->addWidget(leaveOnDeleteBox);

    updateLabels();
    updateShortcutHints();
}

void CompareToolsPanel::addToolButton(QAction *action, const QString &name, const QString &objectName,
                                      const QString &keyGlyph)
{
    if (action == nullptr) {
        return;
    }

    auto *button = new QToolButton(this);
    button->setObjectName(objectName);
    // The state of the button is a mirror of the action, never a copy: the key, the link
    // icon, the menu and this tile all say the same thing.
    button->setCheckable(action->isCheckable());
    button->setChecked(action->isChecked());
    button->setEnabled(action->isEnabled());
    button->setToolTip(tooltipFor(action));
    // A tile of the keypad: its half of the panel wide, one height for all four, so the grid
    // reads as one control instead of four boxes of whatever width their text happens to need.
    button->setMinimumSize(toolMinWidth, toolHeight);
    button->setFixedHeight(toolHeight);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    // The panel is not a keyboard place: clicking a tool must leave the keys on the page.
    button->setFocusPolicy(Qt::NoFocus);
    button->setCursor(Qt::PointingHandCursor);

    auto *content = new QVBoxLayout(button);
    content->setContentsMargins(4, 4, 4, 4);
    content->setSpacing(0);

    // The name first, larger: what the tool does is what the eye looks for. The key it is
    // bound to sits under it in a smaller, quieter line. Both lines are centred in the tile,
    // with the pair of them centred vertically.
    content->addStretch(1);

    auto *nameLabel = new QLabel(name, button);
    nameLabel->setObjectName(objectName + QStringLiteral("Name"));
    // The colours are palette roles, not style sheet colours: a role is looked up when the line
    // is painted, so a theme switch reaches it. See updateTileColors().
    nameLabel->setForegroundRole(QPalette::WindowText);
    nameLabel->setAlignment(Qt::AlignCenter);
    nameLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    nameLabel->setFocusPolicy(Qt::NoFocus);
    QFont nameFont = nameLabel->font();
    nameFont.setPixelSize(12);
    nameLabel->setFont(nameFont);

    auto *keyLabel = new QLabel(button);
    keyLabel->setObjectName(objectName + QStringLiteral("Key"));
    keyLabel->setForegroundRole(QPalette::WindowText);
    keyLabel->setAlignment(Qt::AlignCenter);
    // The two lines are decoration: the click belongs to the button around them.
    keyLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    keyLabel->setFocusPolicy(Qt::NoFocus);
    QFont keyFont = keyLabel->font();
    keyFont.setPixelSize(10);
    keyLabel->setFont(keyFont);

    content->addWidget(nameLabel);
    content->addWidget(keyLabel);
    content->addStretch(1);

    // Two tiles per row, under the row of page labels: the tools are a 2 x 2 keypad.
    if (toolsGrid != nullptr)
        toolsGrid->addWidget(button, 1 + int(toolButtons.size()) / 2, int(toolButtons.size()) % 2);

    toolButtons.append({ action, button, keyLabel, nameLabel, keyGlyph });
    updateTileColors();

    connect(button, &QToolButton::clicked, action, &QAction::trigger);
    connect(action, &QAction::changed, button, [this, action] {
        for (ToolButton &tool : toolButtons) {
            if (tool.action != action) {
                continue;
            }

            const QSignalBlocker blocker(tool.button);
            tool.button->setChecked(action->isChecked());
            tool.button->setEnabled(action->isEnabled());
            tool.button->setToolTip(tooltipFor(action));
            tool.keyLabel->setText(keyText(tool));
            break;
        }
        updateTileColors();
    });
}

void CompareToolsPanel::setState(int leftPage, int leftCount, int rightPage, int rightCount)
{
    this->leftPage = leftPage;
    this->leftCount = leftCount;
    this->rightPage = rightPage;
    this->rightCount = rightCount;
    updateLabels();
}

void CompareToolsPanel::setActiveSide(Side side)
{
    if (activeSide == side) {
        return;
    }

    activeSide = side;
    updateLabels();
}

void CompareToolsPanel::refreshShortcuts()
{
    updateShortcutHints();
}

void CompareToolsPanel::setKeyLayout(KeyLayout layout)
{
    if (toolButtons.size() < 4)
        return;

    // The third tile is the action that opens the comparison, the fourth the one that leaves
    // it. The layout decides which of the two also switches the pane, so the names follow it;
    // the keys under them stay whatever the shortcut editor has.
    ToolButton &third = toolButtons[2];
    ToolButton &fourth = toolButtons[3];
    const bool toggleCloses = layout == KeyLayout::ToggleAndSwitch;
    third.nameLabel->setText(toggleCloses ? tr("Close") : tr("Switch"));
    fourth.nameLabel->setText(toggleCloses ? tr("Switch") : tr("Exit"));

    // The tooltips are the actions' own, and the window has just rewritten them; this also
    // puts the key under each tile in step.
    updateShortcutHints();
    updateTileColors();
}

void CompareToolsPanel::setLeaveOnDelete(bool enabled)
{
    if (leaveOnDeleteBox == nullptr || leaveOnDeleteBox->isChecked() == enabled)
        return;

    // The window is telling the panel what it stored: the switch must not report it back.
    const QSignalBlocker blocker(leaveOnDeleteBox);
    leaveOnDeleteBox->setChecked(enabled);
}

bool CompareToolsPanel::leaveOnDelete() const
{
    return leaveOnDeleteBox != nullptr && leaveOnDeleteBox->isChecked();
}

void CompareToolsPanel::updateShortcutHints()
{
    for (ToolButton &tool : toolButtons) {
        tool.keyLabel->setText(keyText(tool));
        tool.button->setToolTip(tooltipFor(tool.action));
    }
}

QString CompareToolsPanel::keyText(const ToolButton &tool) const
{
    if (tool.action != nullptr && tool.action->shortcut().isEmpty() && !tool.keyGlyph.isEmpty())
        return tool.keyGlyph;

    return shortcutHint(tool.action);
}

void CompareToolsPanel::updateTileColors()
{
    for (ToolButton &tool : toolButtons) {
        // A pressed tile wears the colours of the highlight it is painted with, so the two lines
        // stay readable against the accent; the others use the text of the panel for both, the
        // key one size smaller instead of a lighter colour that a light theme washes out.
        const bool checked = tool.button->isChecked();
        tool.nameLabel->setForegroundRole(checked ? QPalette::HighlightedText : QPalette::WindowText);
        tool.keyLabel->setForegroundRole(checked ? QPalette::HighlightedText : QPalette::WindowText);
    }
}

void CompareToolsPanel::updateLabels()
{
    if (leftLabel == nullptr || rightLabel == nullptr) {
        return;
    }

    const auto pageText = [](int page, int count) {
        if (count <= 0) {
            return QStringLiteral("-/-");
        }
        // The pages are stored from 0.
        return QStringLiteral("%1/%2").arg(page + 1).arg(count);
    };

    leftLabel->setText(tr("L", "left comparison pane") + QStringLiteral("  ") + pageText(leftPage, leftCount));
    rightLabel->setText(tr("R", "right comparison pane") + QStringLiteral("  ") + pageText(rightPage, rightCount));

    QFont leftFont = leftLabel->font();
    leftFont.setBold(activeSide == Side::Left);
    leftLabel->setFont(leftFont);

    QFont rightFont = rightLabel->font();
    rightFont.setBold(activeSide == Side::Right);
    rightLabel->setFont(rightFont);
}

}
}
