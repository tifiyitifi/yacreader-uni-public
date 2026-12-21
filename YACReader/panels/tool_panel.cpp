#include "tool_panel.h"

#include "panel_layout_store.h"
#include "tool_drag_controller.h"
#include "tool_section.h"

#include <QApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QShowEvent>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace YACReader {
namespace Panels {

namespace {

constexpr int kPanelWidth = 340;
constexpr int kMaximumWidth = 780;

bool isPageKey(const QKeyEvent *key)
{
    switch (key->key()) {
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_PageUp:
    case Qt::Key_PageDown:
    case Qt::Key_Home:
    case Qt::Key_End:
        return true;
    default:
        return false;
    }
}

void watchChildren(QObject *filter, QWidget *widget)
{
    widget->installEventFilter(filter);
    for (QWidget *child : widget->findChildren<QWidget *>()) {
        child->installEventFilter(filter);
    }
}

QColor accentColor()
{
    return QColor(0x5B, 0x9B, 0xD5);
}

QString rgba(const QColor &color, int alpha)
{
    return QStringLiteral("rgba(%1,%2,%3,%4)")
            .arg(color.red())
            .arg(color.green())
            .arg(color.blue())
            .arg(alpha);
}

// An opaque mix of two surfaces: the popups the window opens are windows of
// their own and must not show the page through their list.
QColor mixedSurface(const QColor &ground, const QColor &ink, qreal share)
{
    const auto channel = [share](int base, int top) {
        return qRound(base * (1.0 - share) + top * share);
    };
    return QColor(channel(ground.red(), ink.red()), channel(ground.green(), ink.green()),
                  channel(ground.blue(), ink.blue()));
}

} // namespace

QColor ToolPanel::groundColor() const
{
    return groundColorValue;
}

QColor ToolPanel::textColor() const
{
    return textColorValue;
}

QColor ToolPanel::mutedColor() const
{
    return mutedColorValue;
}

QString ToolPanel::panelStyleSheet() const
{
    // Every colour the children take is written here: the window is a
    // style-sheet subtree, so the application palette never reaches them. The
    // theme supplies the ink; the ground and its weights are built from it, so a
    // light theme and a dark one both read.
    const QString text = textColorValue.name();
    const QString muted = rgba(textColorValue, 200);
    const QString faint = rgba(textColorValue, 18);
    const QString line = rgba(textColorValue, 45);
    const QString hover = rgba(textColorValue, 36);
    const QString pressed = rgba(textColorValue, 56);
    const QString disabled = rgba(textColorValue, 120);
    const QString disabledLine = rgba(textColorValue, 22);
    const QString disabledGround = rgba(textColorValue, 10);
    const QString groupHover = rgba(textColorValue, 16);
    const QString groupPressed = rgba(textColorValue, 24);
    const QString track = rgba(textColorValue, 12);
    const QString handle = rgba(textColorValue, 60);
    const QColor accent = accentColor();
    const QString accentSoft = rgba(accent, 170);
    const QColor surface = mixedSurface(groundColorValue, textColorValue, 0.06);

    QStringList rules;
    rules << QStringLiteral("QLabel { color: %1; }").arg(text);
    rules << QStringLiteral("QLabel#toolSectionStatus { color: %1; }").arg(muted);
    rules << QStringLiteral("QLabel#toolSectionTitle { color: %1; font-weight: 600; }").arg(text);
    rules << QStringLiteral("QLabel[muted=\"true\"] { color: %1; }").arg(muted);
    // The window paints the one ground. A scroll area, its viewport and the host
    // it scrolls must not fill themselves: Qt turns the host's autoFillBackground
    // back on in setWidget(), and the application palette would then show over
    // the glass (X35, R9).
    rules << QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget"
                            " { background: transparent; border: none; }");
    rules << QStringLiteral("QWidget#toolPanelSectionHost { background: transparent; }");
    rules << QStringLiteral("QPushButton { color: %1; background: %2;"
                            " border: 1px solid %3; border-radius: 4px; padding: 3px 8px; }")
                     .arg(text, faint, line);
    rules << QStringLiteral("QPushButton:hover { background: %1; }").arg(hover);
    rules << QStringLiteral("QPushButton:pressed { background: %1; }").arg(pressed);
    rules << QStringLiteral("QPushButton:checked { background: %1;"
                            " border-color: %2; color: #FFFFFF; }")
                     .arg(accentSoft, accent.name());
    // A keyed tile paints its name and key as labels inside the button, and the
    // white text of the checked rule does not reach them: the checked tile keeps
    // a quiet ground and shows its state by the accent border instead.
    rules << QStringLiteral("QPushButton[keyedTile=\"true\"]:checked { background: %1;"
                            " border-color: %2; }")
                     .arg(faint, accent.name());
    rules << QStringLiteral("QPushButton[keyedTile=\"true\"]:disabled QLabel { color: %1; }").arg(disabled);
    rules << QStringLiteral("QPushButton:disabled { color: %1; border-color: %2;"
                            " background: %3; }")
                     .arg(disabled, disabledLine, disabledGround);
    rules << QStringLiteral("QToolButton { color: %1; }").arg(text);
    rules << QStringLiteral("QPushButton[groupHeader=\"true\"] { color: %1;"
                            " background: transparent; border: none; border-radius: 4px;"
                            " padding: 2px 6px; font-weight: 600; text-align: left; }")
                     .arg(muted);
    rules << QStringLiteral("QPushButton[groupHeader=\"true\"]:hover { background: %1; }").arg(groupHover);
    rules << QStringLiteral("QPushButton[groupHeader=\"true\"]:checked { background: transparent; }");
    rules << QStringLiteral("QPushButton[groupHeader=\"true\"]:pressed { background: %1; }").arg(groupPressed);
    rules << QStringLiteral("QSpinBox, QDoubleSpinBox, QComboBox, QListWidget"
                            " { color: %1; background: %2; border: 1px solid %3;"
                            " border-radius: 3px; }")
                     .arg(text, faint, line);
    rules << QStringLiteral("QComboBox QAbstractItemView { color: %1; background: %2;"
                            " border: 1px solid %3; selection-background-color: %4;"
                            " selection-color: #FFFFFF; outline: none; }")
                     .arg(text, surface.name(), line, accent.name());
    rules << QStringLiteral("QListWidget::item:selected { background: %1; color: #FFFFFF; }").arg(accentSoft);
    rules << QStringLiteral("QProgressBar { color: %1; background: %2; border: 1px solid %3;"
                            " border-radius: 3px; text-align: center; }")
                     .arg(text, faint, line);
    rules << QStringLiteral("QProgressBar::chunk { background: %1; border-radius: 2px; }").arg(accent.name());
    rules << QStringLiteral("QCheckBox { color: %1; }").arg(text);
    rules << QStringLiteral("QScrollBar:vertical { background: %1; width: 10px; }").arg(track);
    rules << QStringLiteral("QScrollBar::handle:vertical { background: %1; min-height: 20px;"
                            " border-radius: 2px; }")
                     .arg(handle);
    rules << QStringLiteral("QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical"
                            " { height: 0; background: none; border: none; }");

    return rules.join(QLatin1Char('\n'));
}

void ToolPanel::applyTheme(const Theme &theme)
{
    const QColor themeGround = theme.goToFlowWidget.flowBackgroundColor;
    const QColor themeInk = theme.goToFlowWidget.flowTextColor;

    groundColorValue = themeGround.isValid() ? themeGround : QColor(0, 0, 0);
    groundColorValue.setAlpha(195);
    textColorValue = themeInk.isValid() ? themeInk : QColor(0xEC, 0xEC, 0xF0);
    mutedColorValue = textColorValue;
    mutedColorValue.setAlpha(200);

    // The window is a style-sheet subtree, so the reader palette stops at it.
    // Give the children the theme's roles here instead of the desktop's.
    QColor surface = themeGround.isValid() ? themeGround : QColor(0, 0, 0);
    surface.setAlpha(255);
    QPalette palette = this->palette();
    palette.setColor(QPalette::Window, surface);
    palette.setColor(QPalette::Base, surface);
    palette.setColor(QPalette::Button, surface);
    palette.setColor(QPalette::WindowText, textColorValue);
    palette.setColor(QPalette::Text, textColorValue);
    palette.setColor(QPalette::ButtonText, textColorValue);
    palette.setColor(QPalette::Highlight, accentColor());
    palette.setColor(QPalette::HighlightedText, Qt::white);
    setPalette(palette);

    setStyleSheet(panelStyleSheet());
    update();
}

ToolPanel::ToolPanel(QWidget *parent)
    : FloatingPanel(parent)
{
    setObjectName(QStringLiteral("toolPanel"));
    setMinimumSize(240, 120);
    setFocusPolicy(Qt::StrongFocus);
    setResizable(true);
    setFadeEnabled(true);
    setMaximumSizeFraction(QSizeF(0.5, 0.85), kMaximumWidth);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // The window's own bar: the only part that moves the window. A section's
    // title reorders the section instead, so the two gestures never compete.
    headerBar = new QWidget(this);
    headerBar->setObjectName(QStringLiteral("toolPanelHeader"));
    headerBar->setFixedHeight(30);
    auto *headerRow = new QHBoxLayout(headerBar);
    headerRow->setContentsMargins(10, 0, 4, 0);
    headerRow->setSpacing(4);

    windowDrag = new PanelDragHandle(headerBar);
    windowDrag->setObjectName(QStringLiteral("toolPanelDragHandle"));
    windowDrag->setTarget(this);
    titleLabel = new QLabel(windowDrag);
    titleLabel->setObjectName(QStringLiteral("toolPanelTitle"));
    windowDrag->contentLayout()->addWidget(titleLabel);
    windowDrag->contentLayout()->addStretch(1);
    headerRow->addWidget(windowDrag, 1);

    settingsToolButton = new QToolButton(headerBar);
    settingsToolButton->setObjectName(QStringLiteral("toolPanelSettings"));
    settingsToolButton->setAutoRaise(true);
    settingsToolButton->setFocusPolicy(Qt::NoFocus);
    settingsToolButton->setFixedSize(20, 20);
    settingsToolButton->setText(QStringLiteral("\u2699"));
    settingsToolButton->setCheckable(true);
    settingsToolButton->setToolTip(tr("Settings and diagnostics"));
    settingsToolButton->hide();
    headerRow->addWidget(settingsToolButton);
    connect(settingsToolButton, &QToolButton::toggled, this, [this](bool open) {
        if (!settingsId.isEmpty()) {
            setSectionVisible(settingsId, open);
            if (open) {
                if (ToolSection *section = this->section(settingsId)) {
                    section->show();
                }
            }
        }
    });

    closeToolButton = new QToolButton(headerBar);
    closeToolButton->setObjectName(QStringLiteral("toolPanelClose"));
    closeToolButton->setAutoRaise(true);
    closeToolButton->setFocusPolicy(Qt::NoFocus);
    closeToolButton->setFixedSize(20, 20);
    closeToolButton->setText(QStringLiteral("\u00d7"));
    closeToolButton->setToolTip(tr("Hide the tools"));
    headerRow->addWidget(closeToolButton);
    connect(closeToolButton, &QToolButton::clicked, this, [this] {
        hide();
        emit closeRequested();
    });

    layout->addWidget(headerBar);

    // The state of the book is a strip of its own under the title: it does not
    // scroll with the sections and it is not squeezed into the title bar.
    statusStrip = new QWidget(this);
    statusStrip->setObjectName(QStringLiteral("toolPanelStatus"));
    auto *statusLayout = new QVBoxLayout(statusStrip);
    statusLayout->setContentsMargins(10, 0, 10, 6);
    statusLayout->setSpacing(2);
    statusStrip->hide();
    layout->addWidget(statusStrip);

    scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("toolPanelSections"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    layout->addWidget(scroll, 1);

    sectionsWidget = new QWidget(scroll);
    sectionsWidget->setObjectName(QStringLiteral("toolPanelSectionHost"));
    sectionsWidget->setAutoFillBackground(false);
    sectionsLayout = new QVBoxLayout(sectionsWidget);
    sectionsLayout->setContentsMargins(0, 0, 0, 0);
    sectionsLayout->setSpacing(2);
    sectionsLayout->addStretch(1);
    scroll->setWidget(sectionsWidget);
    // QScrollArea::setWidget() turns the content's autoFillBackground back on, and
    // the content would then paint the application palette over the window's ground
    // (a light desktop turned the sections white). The sheet also keeps the host
    // transparent, so a later setWidget cannot bring the block back (X35, R9).
    sectionsWidget->setAutoFillBackground(false);

    insertLine = new QFrame(sectionsWidget);
    insertLine->setObjectName(QStringLiteral("toolPanelInsertLine"));
    insertLine->setFixedHeight(2);
    insertLine->setStyleSheet(QStringLiteral("background: #5B9BD5; border: none;"));
    insertLine->hide();

    drag = new ToolDragController(this, this);
    // A hidden window hides every block it holds, and a shown one shows the
    // blocks that are switched on: the menu that names them follows the window
    // and not only the block.
    connect(this, &FloatingPanel::visibilityChanged, this, [this](bool visible) {
        for (ToolSection *section : sectionList) {
            emit sectionVisibilityChanged(section->id(), visible && !section->isHidden());
        }
    });
    watchChildren(this, this);
    // A window exists when the reader asks for it: an unshown child would else
    // count as visible to the caller that decides whether to show it.
    hide();

    // The colours belong to the reader theme, so the window reads them and
    // follows a change from here on (X19, D:0005).
    initTheme(this);
}

ToolPanel::~ToolPanel() = default;

void ToolPanel::setHostId(const QString &id)
{
    hostIdValue = id;
}

QString ToolPanel::hostId() const
{
    return hostIdValue;
}

void ToolPanel::setTearOffEnabled(bool enabled)
{
    tearOffEnabled = enabled;
}

bool ToolPanel::isTearOffEnabled() const
{
    return tearOffEnabled;
}

bool ToolPanel::isSectionWindow() const
{
    return sectionWindow;
}

void ToolPanel::setSectionWindow(bool value)
{
    sectionWindow = value;
}

void ToolPanel::setStatusWidget(QWidget *widget)
{
    auto *layout = qobject_cast<QVBoxLayout *>(statusStrip->layout());
    if (status != nullptr) {
        layout->removeWidget(status);
        status->deleteLater();
    }
    status = widget;
    if (status == nullptr) {
        statusStrip->hide();
        return;
    }
    status->setParent(statusStrip);
    layout->addWidget(status);
    statusStrip->show();
    watchChildren(this, status);
}

QWidget *ToolPanel::statusWidget() const
{
    return status;
}

void ToolPanel::setStatusVisible(bool visible)
{
    statusStrip->setVisible(visible && status != nullptr);
}

void ToolPanel::setContent(QWidget *widget)
{
    if (flatContent == widget) {
        return;
    }
    if (flatContent != nullptr) {
        flatContent->hide();
        flatContent->deleteLater();
        flatContent = nullptr;
    }
    flatContent = widget;
    if (flatContent == nullptr) {
        updateGeometry();
        return;
    }
    flatContent->setParent(sectionsWidget);
    applyOrder(sectionList);
    watchChildren(this, flatContent);
    updateGeometry();
}

QWidget *ToolPanel::contentWidget() const
{
    return flatContent;
}

void ToolPanel::setBlockContent(QWidget *widget)
{
    if (blockWidget == widget) {
        return;
    }
    if (blockWidget != nullptr) {
        blockWidget->hide();
        blockWidget->deleteLater();
        blockWidget = nullptr;
    }
    blockWidget = widget;
    if (blockWidget == nullptr) {
        updateGeometry();
        return;
    }
    blockWidget->setParent(sectionsWidget);
    blockWidget->setVisible(blockWanted);
    applyOrder(sectionList);
    watchChildren(this, blockWidget);
    updateGeometry();
}

QWidget *ToolPanel::blockContent() const
{
    return blockWidget;
}

void ToolPanel::setBlockVisible(bool visible)
{
    blockWanted = visible;
    if (blockWidget != nullptr) {
        blockWidget->setVisible(visible);
    }
    updateGeometry();
}

bool ToolPanel::isBlockVisible() const
{
    return blockWanted;
}

bool ToolPanel::applyContentRevision(int revision)
{
    PanelLayoutStore &store = PanelLayoutStore::shared();
    QSettings *settings = store.settings();
    if (settings == nullptr) {
        return false;
    }
    const QString key = QStringLiteral("panels/v1/content/%1").arg(layoutId());
    if (settings->value(key, 0).toInt() == revision) {
        return false;
    }
    settings->setValue(key, revision);
    if (!store.hasSize(layoutId())) {
        return false;
    }
    resetSize();
    return true;
}

void ToolPanel::ensureContentFits()
{
    if ((flatContent == nullptr && blockWidget == nullptr) || !isVisible()) {
        return;
    }
    int wanted = naturalSize().height();
    if (QWidget *host = parentWidget()) {
        wanted = qMin(wanted, host->height());
    }
    if (wanted > height()) {
        resize(width(), wanted);
        // A taller panel may no longer fit where it was: keep its bottom inside
        // the reader instead of letting the last group fall off the screen.
        clampToParent();
    }
}

void ToolPanel::setTitle(const QString &title)
{
    titleLabel->setText(title);
    titleLabel->setVisible(!title.isEmpty());
}

QString ToolPanel::title() const
{
    return titleLabel->text();
}

PanelDragHandle *ToolPanel::windowHandle() const
{
    return windowDrag;
}

ToolDragController *ToolPanel::dragController() const
{
    return drag;
}

QToolButton *ToolPanel::closeButton() const
{
    return closeToolButton;
}

void ToolPanel::setSettingsSection(const QString &id)
{
    settingsId = id;
    settingsToolButton->setVisible(!settingsId.isEmpty());
    if (!settingsId.isEmpty()) {
        // A settings block is not one of the tools the reader starts with.
        setSectionVisible(settingsId, false);
    }
}

QString ToolPanel::settingsSection() const
{
    return settingsId;
}

QToolButton *ToolPanel::settingsButton() const
{
    return settingsToolButton;
}

void ToolPanel::addSection(ToolSection *section)
{
    insertSection(section, sectionList.size());
}

void ToolPanel::insertSection(ToolSection *section, int index)
{
    if (section == nullptr || sectionList.contains(section)) {
        return;
    }
    index = qBound(0, index, sectionList.size());
    sectionList.insert(index, section);
    if (!defaultOrder.contains(section->id())) {
        defaultOrder.append(section->id());
    }
    noteHome(section->id());
    section->setParent(sectionsWidget);
    drag->watch(section);
    watchSection(section);
    watchChildren(this, section);
    section->setVisible(wanted.value(section->id(), true));
    applyOrder(sectionList);
}

ToolSection *ToolPanel::takeSection(ToolSection *section)
{
    if (section == nullptr || !sectionList.contains(section)) {
        return nullptr;
    }
    sectionList.removeOne(section);
    sectionsLayout->removeWidget(section);
    drag->unwatch(section);
    section->setParent(nullptr);
    if (dragSection == section) {
        cancelSectionDrag();
    }
    applyOrder(sectionList);
    // A window made by a tear-off goes away once its last section is gone. The
    // window that did the tearing is never one of those: it is the primary.
    if (sectionWindow && sectionList.isEmpty()) {
        hide();
        emit windowEmptied(this);
    }
    return section;
}

void ToolPanel::removeSection(ToolSection *section)
{
    takeSection(section);
}

QList<ToolSection *> ToolPanel::sections() const
{
    return sectionList;
}

ToolSection *ToolPanel::section(const QString &id) const
{
    for (ToolSection *section : sectionList) {
        if (section->id() == id) {
            return section;
        }
    }
    return nullptr;
}

int ToolPanel::sectionCount() const
{
    return sectionList.size();
}

void ToolPanel::setSectionVisible(const QString &id, bool visible)
{
    const bool before = isSectionVisible(id);
    wanted[id] = visible;
    if (ToolSection *section = this->section(id)) {
        // The gear asks for "settings and diagnostics": answering with a folded
        // block would show its title and nothing else.
        if (visible && id == settingsId && section->isCollapsed()) {
            section->setCollapsed(false);
        }
        section->setVisible(visible);
    }
    if (before != visible) {
        emit sectionVisibilityChanged(id, visible);
    }
    if (!isVisible() || before == visible || !visible) {
        return;
    }
    // A block that opens below the fold is a block the reader has to hunt for.
    // The body has not been laid out yet, so grow to it and bring it into view on
    // the next turn: `naturalSize()` is then the height of the open blocks.
    QTimer::singleShot(0, this, [this, id] {
        if (!isVisible()) {
            return;
        }
        ensureContentFits();
        if (scroll == nullptr || sectionsWidget == nullptr) {
            return;
        }
        if (ToolSection *target = section(id)) {
            // `ensureWidgetVisible` centres a block taller than the viewport, which
            // hides its title above the fold: the reader asked for the settings, so
            // show them from their first row.
            const int top = target->mapTo(sectionsWidget, QPoint(0, 0)).y();
            scroll->verticalScrollBar()->setValue(qMax(0, top - 4));
        }
    });
}

bool ToolPanel::isSectionVisible(const QString &id) const
{
    return wanted.value(id, true);
}

QStringList ToolPanel::sectionOrder() const
{
    QStringList ids;
    ids.reserve(sectionList.size());
    for (ToolSection *section : sectionList) {
        ids.append(section->id());
    }
    return ids;
}

void ToolPanel::applySectionOrder(const QStringList &ids)
{
    if (ids.isEmpty() || sectionList.isEmpty()) {
        return;
    }
    QList<ToolSection *> ordered;
    ordered.reserve(sectionList.size());
    for (const QString &id : ids) {
        if (ToolSection *section = this->section(id)) {
            if (!ordered.contains(section)) {
                ordered.append(section);
            }
        }
    }
    // A section the stored order does not name (a build added one) stays, after
    // the ones it does name.
    for (ToolSection *section : sectionList) {
        if (!ordered.contains(section)) {
            ordered.append(section);
        }
    }
    applyOrder(ordered);
}

void ToolPanel::restoreSectionOrder()
{
    applySectionOrder(PanelLayoutStore::shared().hostSections(hostIdValue));
}

void ToolPanel::storeSectionOrder()
{
    PanelLayoutStore::shared().setHostSections(hostIdValue, sectionOrder());
}

ToolPanel *ToolPanel::toolWindowAt(const QPoint &globalPosition) const
{
    QWidget *pane = parentWidget();
    if (pane == nullptr) {
        return nullptr;
    }
    const QPoint inPane = pane->mapFromGlobal(globalPosition);
    for (ToolPanel *window : pane->findChildren<ToolPanel *>()) {
        if (window == this || window->isHidden()) {
            continue;
        }
        if (window->geometry().contains(inPane)) {
            return window;
        }
    }
    return nullptr;
}

bool ToolPanel::adoptSection(ToolSection *section, int index)
{
    if (section == nullptr) {
        return false;
    }
    if (sectionList.contains(section)) {
        if (index < 0) {
            return true;
        }
        QList<ToolSection *> order = sectionList;
        order.removeOne(section);
        order.insert(qBound(0, index, order.size()), section);
        applyOrder(order);
        storeSectionOrder();
        emit sectionOrderChanged();
        return true;
    }

    // The section knows its window only through its parents: the body sits in
    // the scrolled host, which sits in the window.
    ToolPanel *owner = nullptr;
    for (QWidget *widget = section->parentWidget(); widget != nullptr; widget = widget->parentWidget()) {
        if (auto *panel = qobject_cast<ToolPanel *>(widget)) {
            owner = panel;
            break;
        }
    }
    if (owner != nullptr) {
        owner->takeSection(section);
    }
    insertSection(section, index < 0 ? sectionList.size() : qBound(0, index, sectionList.size()));
    PanelLayoutStore::shared().setSectionDetached(section->id(), false);
    storeSectionOrder();
    if (owner != nullptr && owner != this) {
        owner->storeSectionOrder();
    }
    emit sectionOrderChanged();
    return true;
}

ToolPanel *ToolPanel::tearOffSection(ToolSection *section, const QPoint &globalPosition)
{
    if (section == nullptr || !sectionList.contains(section) || parentWidget() == nullptr) {
        return nullptr;
    }
    ToolPanel *window = createSectionWindow(section);
    if (window == nullptr) {
        return nullptr;
    }
    // The header stays under the pointer that carried it.
    const QPoint inPane = parentWidget()->mapFromGlobal(globalPosition);
    window->applyPosition(inPane - QPoint(26, 16));
    window->show();
    window->raise();
    window->storePosition();
    emit sectionTornOff(section, window);
    return window;
}

void ToolPanel::restoreDetachedSections()
{
    if (sectionWindow || hostIdValue.isEmpty()) {
        return;
    }
    PanelLayoutStore &store = PanelLayoutStore::shared();
    const QList<ToolSection *> current = sectionList;
    for (ToolSection *section : current) {
        if (!store.sectionDetached(section->id())) {
            continue;
        }
        if (homeOf(section->id()) != hostIdValue) {
            continue;
        }
        if (ToolPanel *window = createSectionWindow(section)) {
            emit sectionTornOff(section, window);
        }
    }
}

ToolPanel *ToolPanel::createSectionWindow(ToolSection *section)
{
    QWidget *pane = parentWidget();
    if (pane == nullptr || section == nullptr) {
        return nullptr;
    }
    const QString id = section->id();
    const bool wasVisible = !section->isHidden();
    auto *window = new ToolPanel(pane);
    window->setSectionWindow(true);
    window->setTearOffEnabled(tearOffEnabled);
    window->setHostId(id + QStringLiteral(".window"));
    window->setLayoutId(id + QStringLiteral(".window"));
    window->setTitle(section->title());
    // The block keeps reporting from its new window: one signal reaches the
    // menu whichever window holds the section.
    connect(window, &ToolPanel::sectionVisibilityChanged, this, &ToolPanel::sectionVisibilityChanged);
    connect(window, &FloatingPanel::visibilityChanged, this, [this, window](bool visible) {
        for (ToolSection *held : window->sections()) {
            emit sectionVisibilityChanged(held->id(), visible && !held->isHidden());
        }
    });
    takeSection(section);
    window->addSection(section);
    window->setSectionVisible(id, wasVisible);
    window->resize(window->naturalSize());
    window->restorePosition();
    window->restoreSize();
    PanelLayoutStore::shared().setSectionDetached(id, true);
    storeSectionOrder();
    window->storeSectionOrder();
    return window;
}

QString ToolPanel::homeOf(const QString &sectionId) const
{
    if (homeHosts.contains(sectionId)) {
        return homeHosts.value(sectionId);
    }
    return PanelLayoutStore::shared().sectionHome(sectionId);
}

void ToolPanel::noteHome(const QString &sectionId)
{
    if (sectionId.isEmpty()) {
        return;
    }
    PanelLayoutStore &store = PanelLayoutStore::shared();
    // The first window to hold a section owns it for good, whichever window
    // later holds it. The store is the shared answer; the hash keeps a window
    // built without an id (a test) working on its own.
    if (!homeHosts.contains(sectionId) && !hostIdValue.isEmpty()) {
        const QString stored = store.sectionHome(sectionId);
        homeHosts.insert(sectionId, stored.isEmpty() ? hostIdValue : stored);
    }
    if (!hostIdValue.isEmpty() && store.sectionHome(sectionId).isEmpty()) {
        store.setSectionHome(sectionId, hostIdValue);
    }
}

void ToolPanel::resetLayout()
{
    if (sectionWindow) {
        return;
    }
    const QString home = hostIdValue;

    QList<ToolPanel *> tornWindows;
    if (QWidget *pane = parentWidget()) {
        for (ToolPanel *window : pane->findChildren<ToolPanel *>()) {
            if (window != this && window->isSectionWindow()) {
                tornWindows.append(window);
            }
        }
    }

    QList<ToolSection *> returning;
    for (ToolPanel *window : tornWindows) {
        for (ToolSection *section : window->sections()) {
            if (home.isEmpty() || window->homeOf(section->id()) == home) {
                returning.append(section);
            }
        }
    }
    for (ToolSection *section : returning) {
        ToolPanel *owner = nullptr;
        for (QWidget *widget = section->parentWidget(); widget != nullptr; widget = widget->parentWidget()) {
            if (auto *panel = qobject_cast<ToolPanel *>(widget)) {
                owner = panel;
                break;
            }
        }
        if (owner != nullptr && owner != this) {
            owner->takeSection(section);
        }
        insertSection(section, sectionList.size());
    }
    for (ToolPanel *window : tornWindows) {
        if (window->sectionCount() == 0) {
            window->hide();
            delete window;
        }
    }

    PanelLayoutStore &store = PanelLayoutStore::shared();
    store.reset();
    // The home is part of the layout and was just forgotten: write it again for
    // the sections that are here, so the next reset still knows.
    if (!home.isEmpty()) {
        for (ToolSection *section : sectionList) {
            store.setSectionHome(section->id(), home);
        }
    }

    // The default layout opens every block again: without an accordion there is
    // no single block to leave open.
    for (ToolSection *section : sectionList) {
        section->setCollapsed(false);
        setSectionVisible(section->id(), true);
    }
    if (!settingsId.isEmpty()) {
        setSectionVisible(settingsId, false);
    }
    applySectionOrder(defaultOrder);
    resetPosition();
    resetSize();
    show();
    raise();
}

ToolSection *ToolPanel::sectionAt(const QPoint &positionInPanel) const
{
    if (sectionsWidget == nullptr) {
        return nullptr;
    }
    const QPoint local = sectionsWidget->mapFrom(this, positionInPanel);
    for (ToolSection *section : sectionList) {
        if (!section->isVisible()) {
            continue;
        }
        if (section->geometry().contains(local)) {
            return section;
        }
    }
    return nullptr;
}

int ToolPanel::insertionIndexAt(const QPoint &positionInPanel) const
{
    if (sectionsWidget == nullptr) {
        return -1;
    }
    const QPoint local = sectionsWidget->mapFrom(this, positionInPanel);
    int index = 0;
    for (ToolSection *section : sectionList) {
        if (section == dragSection || !section->isVisible()) {
            continue;
        }
        if (local.y() < section->geometry().center().y()) {
            return index;
        }
        ++index;
    }
    return index;
}

void ToolPanel::beginSectionDrag(ToolSection *section)
{
    if (section == nullptr || !sectionList.contains(section)) {
        return;
    }
    dragSection = section;
    dragIndex = -1;
    dragGlobal = QPoint();
    dragHasGlobal = false;
    dragOutside = false;
}

void ToolPanel::updateSectionDrag(const QPoint &positionInPanel)
{
    if (dragSection == nullptr) {
        return;
    }
    dragHasGlobal = false;
    dragOutside = false;
    applyDragPosition(positionInPanel);
}

void ToolPanel::updateSectionDragAt(const QPoint &globalPosition)
{
    if (dragSection == nullptr) {
        return;
    }
    dragGlobal = globalPosition;
    dragHasGlobal = true;
    const QPoint local = mapFromGlobal(globalPosition);
    if (!rect().contains(local)) {
        // The pointer left this window: the section would be torn off or join
        // the window under it, so no line is drawn here.
        dragOutside = true;
        dragIndex = -1;
        hideInsertLine();
        return;
    }
    dragOutside = false;
    applyDragPosition(local);
}

void ToolPanel::applyDragPosition(const QPoint &positionInPanel)
{
    const int index = insertionIndexAt(positionInPanel);
    if (index < 0 || index == dragIndex) {
        return;
    }
    dragIndex = index;
    showInsertLine(index);
}

void ToolPanel::finishSectionDrag()
{
    ToolSection *dragged = dragSection;
    const int index = dragIndex;
    const bool outside = dragOutside && dragHasGlobal && tearOffEnabled;
    const QPoint global = dragGlobal;
    hideInsertLine();
    dragSection = nullptr;
    dragIndex = -1;
    dragOutside = false;
    dragHasGlobal = false;
    if (dragged == nullptr) {
        emit sectionDragFinished(nullptr, -1);
        return;
    }

    if (outside) {
        // Another window under the pointer takes the section at its own line.
        if (ToolPanel *target = toolWindowAt(global)) {
            const int landing = target->insertionIndexAt(target->mapFromGlobal(global));
            if (target->adoptSection(dragged, landing)) {
                emit sectionDragFinished(dragged, landing);
                return;
            }
        }
        if (tearOffSection(dragged, global) != nullptr) {
            emit sectionDragFinished(dragged, 0);
            return;
        }
        emit sectionDragFinished(dragged, -1);
        return;
    }

    if (index < 0) {
        emit sectionDragFinished(dragged, -1);
        return;
    }
    QList<ToolSection *> order = sectionList;
    order.removeOne(dragged);
    const int landing = qBound(0, index, order.size());
    order.insert(landing, dragged);
    applyOrder(order);
    storeSectionOrder();
    emit sectionOrderChanged();
    emit sectionDragFinished(dragged, landing);
}

void ToolPanel::cancelSectionDrag()
{
    hideInsertLine();
    ToolSection *dragged = dragSection;
    dragSection = nullptr;
    dragIndex = -1;
    dragOutside = false;
    dragHasGlobal = false;
    emit sectionDragFinished(dragged, -1);
}

bool ToolPanel::isDraggingSection() const
{
    return dragSection != nullptr;
}

ToolSection *ToolPanel::draggedSection() const
{
    return dragSection;
}

int ToolPanel::dragInsertIndex() const
{
    return dragIndex;
}

QSize ToolPanel::naturalSize() const
{
    int width = kPanelWidth;
    if (blockWidget != nullptr && blockWidget->isVisible()) {
        width = qMax(width, blockWidget->sizeHint().width() + 20);
    }
    if (flatContent != nullptr && flatContent->isVisible()) {
        width = qMax(width, flatContent->sizeHint().width() + 20);
    }
    for (ToolSection *section : sectionList) {
        if (!section->isVisible()) {
            continue;
        }
        width = qMax(width, section->sizeHint().width());
    }
    width = qBound(kPanelWidth, width, 480);
    return QSize(width, qBound(160, contentHeight(), 820)).expandedTo(minimumSize());
}

int ToolPanel::contentHeight() const
{
    int height = 8 + (headerBar != nullptr ? headerBar->height() : 0);
    int items = 0;
    if (blockWidget != nullptr && blockWidget->isVisible()) {
        height += blockWidget->sizeHint().height();
        ++items;
    }
    if (flatContent != nullptr && flatContent->isVisible()) {
        height += flatContent->sizeHint().height();
        ++items;
    }
    if (statusStrip != nullptr && statusStrip->isVisible()) {
        height += statusStrip->sizeHint().height();
    }
    for (ToolSection *section : sectionList) {
        if (!section->isVisible()) {
            continue;
        }
        height += section->sizeHint().height();
        ++items;
    }
    if (sectionsLayout != nullptr && items > 1) {
        height += sectionsLayout->spacing() * (items - 1);
    }
    return height;
}

void ToolPanel::shrinkToContent(int releasedHeight)
{
    QWidget *host = nullptr;
    if (blockWidget != nullptr && blockWidget->isVisible()) {
        host = blockWidget;
    } else if (flatContent != nullptr && flatContent->isVisible()) {
        host = flatContent;
    }
    if (host == nullptr || !isVisible()) {
        return;
    }
    // The group that just closed has not been laid out yet: activate the layout
    // so `sizeHint()` is the height of the open groups, not the one before.
    if (host->layout() != nullptr) {
        host->layout()->activate();
    }
    // The whole content, not the capped natural size: a window grown to the
    // scroll area's need is not taller than its content, and taking that height
    // back only made the next update grow it again (X39).
    int wanted = contentHeight();
    if (releasedHeight > 0) {
        wanted = qMin(wanted, qMax(minimumHeight(), height() - releasedHeight));
    }
    if (QWidget *host = parentWidget()) {
        wanted = qMin(wanted, host->height());
    }
    if (wanted < height()) {
        resize(width(), wanted);
        clampToParent();
    }
}

void ToolPanel::showEvent(QShowEvent *event)
{
    FloatingPanel::showEvent(event);
    // The layout is only active once the window is on screen, so the size the
    // groups ask for is known here and not when the window was built: grow to it
    // on the first paint, or the last groups start behind a scroll.
    QTimer::singleShot(0, this, [this] { ensureContentFits(); });
}

void ToolPanel::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QColor border = textColorValue;
    border.setAlpha(28);
    painter.setPen(QPen(border, 1));
    painter.setBrush(groundColorValue);
    painter.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 8, 8);
}

bool ToolPanel::eventFilter(QObject *watched, QEvent *event)
{
    // A button that has the focus must not keep the page keys for itself: the
    // reader turns the page while the window is focused. A field (a step, a
    // list, a combo) keeps its own keys, which is why only buttons forward.
    //
    // The shortcut override goes first: the manual cut holds bare Up/Down as
    // scroll keys (W118), and a reader who also bound the page turn to them
    // would otherwise never reach the button's forwarded key press.
    if (event->type() == QEvent::ShortcutOverride) {
        auto *key = static_cast<QKeyEvent *>(event);
        auto *widget = qobject_cast<QWidget *>(watched);
        if (widget != nullptr && qobject_cast<QAbstractButton *>(widget) != nullptr && isPageKey(key)) {
            QWidget *reader = parentWidget();
            if (reader != nullptr) {
                QKeyEvent forwarded(key->type(), key->key(), key->modifiers(), key->text(), key->isAutoRepeat(),
                                    key->count());
                QApplication::sendEvent(reader, &forwarded);
                if (forwarded.isAccepted()) {
                    event->accept();
                    return true;
                }
            }
        }
    }
    if (event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        auto *widget = qobject_cast<QWidget *>(watched);
        if (widget != nullptr && qobject_cast<QAbstractButton *>(widget) != nullptr && isPageKey(key)) {
            QWidget *reader = parentWidget();
            if (reader != nullptr) {
                QKeyEvent forwarded(key->type(), key->key(), key->modifiers(), key->text(), key->isAutoRepeat(),
                                    key->count());
                QApplication::sendEvent(reader, &forwarded);
            }
            return true;
        }
    }
    // The pointer can come from outside straight onto a button or a field: the
    // child reports it so the fade cannot stay dimmed while the pointer is on
    // the window.
    if (event->type() == QEvent::Enter || event->type() == QEvent::Leave) {
        updateFade();
    }
    return FloatingPanel::eventFilter(watched, event);
}

void ToolPanel::applyOrder(const QList<ToolSection *> &order)
{
    sectionList = order;
    while (QLayoutItem *item = sectionsLayout->takeAt(0)) {
        delete item;
    }
    if (blockWidget != nullptr) {
        sectionsLayout->addWidget(blockWidget);
        blockWidget->setVisible(blockWanted);
    }
    if (flatContent != nullptr) {
        sectionsLayout->addWidget(flatContent);
    }
    for (ToolSection *section : sectionList) {
        if (section->parentWidget() != sectionsWidget) {
            section->setParent(sectionsWidget);
        }
        sectionsLayout->addWidget(section);
    }
    sectionsLayout->addWidget(insertLine);
    insertLine->hide();
    sectionsLayout->addStretch(1);
    for (ToolSection *section : sectionList) {
        section->setVisible(wanted.value(section->id(), true));
    }
}

void ToolPanel::showInsertLine(int index)
{
    QList<ToolSection *> others;
    for (ToolSection *section : sectionList) {
        if (section != dragSection && section->isVisible()) {
            others.append(section);
        }
    }
    QWidget *before = index < others.size() ? others.at(index) : nullptr;
    int layoutIndex = -1;
    for (int i = 0; i < sectionsLayout->count(); ++i) {
        QLayoutItem *item = sectionsLayout->itemAt(i);
        if (item->spacerItem() != nullptr) {
            layoutIndex = i;
            break;
        }
        if (before != nullptr && item->widget() == before) {
            layoutIndex = i;
            break;
        }
    }
    if (layoutIndex < 0) {
        return;
    }
    sectionsLayout->removeWidget(insertLine);
    sectionsLayout->insertWidget(layoutIndex, insertLine);
    insertLine->show();
}

void ToolPanel::hideInsertLine()
{
    insertLine->hide();
}

void ToolPanel::watchSection(ToolSection *section)
{
    connect(section, &ToolSection::closeRequested, this, [this, section] {
        setSectionVisible(section->id(), false);
        if (section->id() == settingsId) {
            const QSignalBlocker blocker(settingsToolButton);
            settingsToolButton->setChecked(false);
        }
        emit sectionCloseRequested(section);
    });
    connect(section, &ToolSection::collapsedChanged, this, [this] {
        // A folded section changes how much the window would like to be, never
        // the size the reader chose.
        updateGeometry();
    });
}

} // namespace Panels
} // namespace YACReader
