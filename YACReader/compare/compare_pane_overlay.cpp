#include "compare_pane_overlay.h"

#include "viewer.h"

#include <QAbstractButton>
#include <QApplication>
#include <QEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QScreen>
#include <QVBoxLayout>

namespace YACReader {
namespace Compare {

namespace {

// The single slot of a pane: a lit bulb for the pane that has the keys, the two rings of the
// link for the other one. Both are drawn instead of loaded from an icon so they take their
// colours from the theme and need no extra resource.
//
// The drawing has to read on a white page as well as on a dark one: the bulb and the rings
// are white, so they sit on a small dark disc instead of directly on the artwork.
class PaneSlotButton : public QAbstractButton
{
public:
    enum class Kind {
        Bulb,
        Linked,
        Unlinked
    };

    explicit PaneSlotButton(QWidget *parent)
        : QAbstractButton(parent)
    {
        // The pane has to keep the keyboard: clicking the slot must not leave the focus on it.
        setFocusPolicy(Qt::NoFocus);
        setFixedSize(22, 22);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
        setProperty("slotKind", "bulb");
    }

    void setKind(Kind kind)
    {
        if (slotKind == kind) {
            return;
        }

        slotKind = kind;
        // Read by the window tests, which have no theme to compare colours against.
        setProperty("slotKind", kind == Kind::Bulb ? "bulb" : (kind == Kind::Linked ? "linked" : "unlinked"));
        update();
    }

    Kind kind() const { return slotKind; }

    void setColors(const QColor &bulb, const QColor &linked, const QColor &unlinked)
    {
        bulbColor = bulb;
        linkedColor = linked;
        unlinkedColor = unlinked;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        // One dark disc behind both drawings: a white bulb or white rings disappear on a
        // white page without it.
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 120));
        painter.drawEllipse(QRectF(1.0, 1.0, 20.0, 20.0));

        if (slotKind == Kind::Bulb) {
            drawBulb(painter);
        } else {
            drawChain(painter, slotKind == Kind::Linked);
        }
    }

private:
    void drawBulb(QPainter &painter) const
    {
        QColor glowColor = bulbColor;
        glowColor.setAlpha(110);
        QRadialGradient glow(rect().center(), 10.0);
        glow.setColorAt(0.0, glowColor);
        glowColor.setAlpha(0);
        glow.setColorAt(1.0, glowColor);
        painter.setPen(Qt::NoPen);
        painter.setBrush(glow);
        painter.drawEllipse(rect());

        QColor fill = bulbColor;
        fill.setAlphaF(0.95);
        painter.setPen(QPen(bulbColor, 1.3));
        painter.setBrush(fill);
        // Glass and screw base: enough of a bulb to read at 22 px.
        painter.drawEllipse(QRectF(4.5, 2.5, 13.0, 12.0));
        painter.drawRoundedRect(QRectF(8.0, 13.5, 6.0, 4.5), 1.2, 1.2);
    }

    void drawChain(QPainter &painter, bool linked) const
    {
        const QColor color = linked ? linkedColor : unlinkedColor;

        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));

        // Two rings. Linked, they interlock in the middle of the slot; unlinked, they sit
        // apart with a clear gap, so the state reads without a second colour.
        const qreal offset = linked ? 3.3 : 6.1;
        const QRectF left(11.0 - offset - 4.4, 6.6, 8.8, 8.8);
        const QRectF right(11.0 + offset - 4.4, 6.6, 8.8, 8.8);
        painter.drawEllipse(left);
        painter.drawEllipse(right);
    }

    Kind slotKind = Kind::Bulb;
    QColor bulbColor { 0xFF, 0xFF, 0xFF };
    QColor linkedColor { 0xFF, 0xFF, 0xFF, 235 };
    QColor unlinkedColor { 0xFF, 0xFF, 0xFF, 110 };
};

// The mark of a pane: the page of this pane as a picture, drawn on the same dark disc as the
// bulb and larger than it, so the eye finds it on the artwork. The picture alone says the page
// stays; the same picture with a cross through it says the page is marked for deletion, like
// the icons of the finder this panel comes from.
class PaneDeleteButton : public QAbstractButton
{
public:
    explicit PaneDeleteButton(QWidget *parent)
        : QAbstractButton(parent)
    {
        // The pane keeps the keyboard: clicking the mark must not leave the focus on it.
        setFocusPolicy(Qt::NoFocus);
        setFixedSize(34, 34);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
        setProperty("marked", false);
        setProperty("saved", false);
    }

    void setMarked(bool marked)
    {
        if (marked == markedFlag)
            return;

        markedFlag = marked;
        // Read by the window tests, which have no theme to compare colours against.
        setProperty("marked", marked);
        update();
    }

    void setSaved(bool saved)
    {
        if (saved == savedFlag)
            return;

        savedFlag = saved;
        setProperty("saved", saved);
        update();
    }

    bool isMarked() const { return markedFlag; }
    bool isSaved() const { return savedFlag; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, underMouse() ? 170 : 130));
        painter.drawEllipse(QRectF(1.0, 1.0, 32.0, 32.0));

        QColor ink(0xFF, 0xFF, 0xFF);
        if (!isEnabled())
            ink.setAlpha(120);
        painter.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);

        // A small picture: what the page is while it stays.
        const QRectF frame(8.0, 8.0, 18.0, 18.0);
        painter.drawRoundedRect(frame, 2.0, 2.0);
        painter.drawEllipse(QPointF(13.0, 13.0), 1.3, 1.3);

        QPainterPath hills;
        hills.moveTo(10.0, 23.0);
        hills.lineTo(14.5, 17.0);
        hills.lineTo(17.5, 20.0);
        hills.lineTo(19.5, 17.5);
        hills.lineTo(24.0, 23.0);
        painter.drawPath(hills);

        if (markedFlag) {
            // The same picture crossed out: this page is going.
            painter.setPen(QPen(QColor(0xFF, 0x5A, 0x4A), 2.2, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(QPointF(9.0, 9.0), QPointF(25.0, 25.0));
            painter.drawLine(QPointF(25.0, 9.0), QPointF(9.0, 25.0));
        } else if (savedFlag) {
            // The same picture with a check: this page is kept.
            painter.setPen(QPen(QColor(0x66, 0xC8, 0x6A), 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            QPainterPath check;
            check.moveTo(QPointF(9.5, 17.5));
            check.lineTo(QPointF(13.5, 21.5));
            check.lineTo(QPointF(22.5, 11.5));
            painter.drawPath(check);
        }
    }

private:
    bool markedFlag = false;
    bool savedFlag = false;
};

}

int ComparePaneOverlay::titleFontPixelSize(const QWidget *reference)
{
    QScreen *screen = nullptr;
    if (reference != nullptr && reference->window() != nullptr)
        screen = reference->window()->screen();
    if (screen == nullptr && !QApplication::screens().isEmpty())
        screen = QApplication::screens().constFirst();

    const int verticalRes = screen != nullptr ? screen->size().height() : 600;
    return verticalRes <= 1024 ? 12 : (verticalRes <= 1200 ? 13 : 16);
}

int ComparePaneOverlay::titleRowHeight(int fontPixelSize)
{
    // The label adds 3 px of padding above and below its text; the rest keeps the row from
    // collapsing when the title is empty.
    return fontPixelSize + 8;
}

QString ComparePaneOverlay::titleStyleSheet(const Theme &theme, int fontPixelSize)
{
    const QColor background = theme.viewer.infoBackgroundColor;
    const QColor text = theme.viewer.defaultTextColor;

    return QStringLiteral("QLabel { color: %1; background-color: rgba(%2, %3, %4, %5);"
                          " padding: 3px 8px; border-radius: 4px; font-size: %6px; }")
            .arg(text.name())
            .arg(background.red())
            .arg(background.green())
            .arg(background.blue())
            .arg(background.alpha())
            .arg(fontPixelSize);
}

ComparePaneOverlay::ComparePaneOverlay(Viewer *pane, Side side)
    : QWidget(pane), pane(pane), side(side)
{
    setObjectName(side == Side::Left ? QStringLiteral("compareLeftOverlay")
                                     : QStringLiteral("compareRightOverlay"));

    fontSizePx = titleFontPixelSize(pane);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    auto *slotButton = new PaneSlotButton(this);
    slotButton->setObjectName(side == Side::Left ? QStringLiteral("compareLeftSlot")
                                                 : QStringLiteral("compareRightSlot"));
    // The second row keeps its height when the slot is hidden: an empty pane must not pull
    // the title down, and the tools of the comparison are placed from this height.
    QSizePolicy slotPolicy = slotButton->sizePolicy();
    slotPolicy.setRetainSizeWhenHidden(true);
    slotButton->setSizePolicy(slotPolicy);
    slot = slotButton;

    titleLabel = new QLabel(this);
    titleLabel->setObjectName(side == Side::Left ? QStringLiteral("compareLeftTitle")
                                                 : QStringLiteral("compareRightTitle"));
    // The title is decoration: clicks belong to the page below it.
    titleLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    titleLabel->setAlignment(Qt::AlignVCenter | (side == Side::Left ? Qt::AlignRight : Qt::AlignLeft));
    titleLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    // A row of its own, kept even when the title is empty (a same-comic comparison shows one
    // title over the divider instead of two here).
    titleLabel->setMinimumHeight(titleRowHeight(fontSizePx));

    // The title on the first row, the bulb or the link on the second one, both against the
    // divider: the two panes read as one header over the two pages. The mark of the page, when
    // it is there, is the third row, under them.
    const Qt::Alignment alignment = side == Side::Left ? Qt::AlignRight : Qt::AlignLeft;
    layout->addWidget(titleLabel, 0, alignment);
    layout->addWidget(slot, 0, alignment);

    auto *deleteSlot = new PaneDeleteButton(this);
    deleteSlot->setObjectName(side == Side::Left ? QStringLiteral("compareLeftDelete")
                                                 : QStringLiteral("compareRightDelete"));
    // Hidden until the window says the duplicate comparison needs it: an empty pane has no
    // page to mark, and a single-comic reader has no comparison at all.
    deleteSlot->hide();
    layout->addWidget(deleteSlot, 0, alignment);
    deleteButton = deleteSlot;
    updateDeleteToolTip();

    // The slot is one button with two jobs: a lit bulb asks for the keyboard, the rings ask the
    // pages to be linked or unlinked. Which one it is has to be read when the mouse goes down:
    // a press can move the control to this pane, and then the rings would already be a bulb by
    // the time the button comes back up.
    connect(slotButton, &QAbstractButton::pressed, this, [this, slotButton] {
        slotPressedWasBulb = slotButton->kind() == PaneSlotButton::Kind::Bulb;
        slotHasPress = true;
    });
    connect(slotButton, &QAbstractButton::clicked, this, [this, slotButton] {
        const bool activates = slotHasPress ? slotPressedWasBulb
                                            : slotButton->kind() == PaneSlotButton::Kind::Bulb;
        slotHasPress = false;
        if (activates) {
            emit activateRequested();
        } else {
            emit linkToggleRequested();
        }
    });
    connect(deleteSlot, &QAbstractButton::clicked, this, &ComparePaneOverlay::deleteMarkRequested);

    initTheme(this);

    if (pane != nullptr) {
        pane->installEventFilter(this);
    }

    setState(true, true);
    hide();
}

void ComparePaneOverlay::setTitle(const QString &title)
{
    fullTitle = title;
    updateTitleText();
    reposition();
}

void ComparePaneOverlay::updateTitleText()
{
    if (titleLabel == nullptr) {
        return;
    }

    if (fullTitle.isEmpty()) {
        titleLabel->clear();
        return;
    }

    const int paneWidth = pane != nullptr ? pane->width() : 0;
    // A long name is cut in the middle: the extension and the beginning both help identify
    // the file.
    const int maxWidth = qBound(80, paneWidth / 3, 360);
    const int textWidth = qMax(10, maxWidth - 16);
    titleLabel->setText(titleLabel->fontMetrics().elidedText(fullTitle, Qt::ElideMiddle, textWidth));
}

void ComparePaneOverlay::setState(bool active, bool linked)
{
    slotActive = active;
    slotLinked = linked;

    if (slot == nullptr) {
        return;
    }

    auto *button = static_cast<PaneSlotButton *>(slot);
    if (active) {
        button->setKind(PaneSlotButton::Kind::Bulb);
    } else {
        button->setKind(linked ? PaneSlotButton::Kind::Linked : PaneSlotButton::Kind::Unlinked);
    }

    updateToolTip();
}

void ComparePaneOverlay::updateToolTip()
{
    if (slot == nullptr) {
        return;
    }

    if (slotActive) {
        slot->setToolTip(tr("This pane has the keyboard; Shift+P switches it"));
    } else if (slotLinked) {
        slot->setToolTip(tr("The pages move together, keeping their difference; click the two rings to unlink them (Shift+L)"));
    } else {
        slot->setToolTip(tr("Pages move separately; click the two rings to link them (Shift+L)"));
    }
}

void ComparePaneOverlay::setSlotVisible(bool visible)
{
    if (slot != nullptr) {
        slot->setVisible(visible);
    }
}

void ComparePaneOverlay::setDeleteVisible(bool visible)
{
    if (deleteButton == nullptr || (!deleteButton->isHidden()) == visible)
        return;

    deleteButton->setVisible(visible);
    // The overlay is content sized: the row that appears has to be part of its size now, not
    // on the next page turn.
    if (layout() != nullptr)
        layout()->activate();
    reposition();
}

void ComparePaneOverlay::setDeleteMarked(bool marked)
{
    if (deleteMarked == marked)
        return;

    deleteMarked = marked;
    updateMark();
}

void ComparePaneOverlay::setSavedMarked(bool saved)
{
    if (savedMarked == saved)
        return;

    savedMarked = saved;
    updateMark();
}

void ComparePaneOverlay::updateMark()
{
    if (auto *button = static_cast<PaneDeleteButton *>(deleteButton)) {
        button->setMarked(deleteMarked && !savedMarked);
        button->setSaved(savedMarked && !deleteMarked);
    }
    updateDeleteToolTip();
}

void ComparePaneOverlay::updateDeleteToolTip()
{
    if (deleteButton == nullptr)
        return;

    if (side == Side::Left) {
        deleteButton->setToolTip(deleteMarked && !savedMarked
                                         ? tr("The left page is marked for deletion; click again to keep it")
                                         : savedMarked && !deleteMarked
                                         ? tr("The left page is marked to keep (4); click to mark it for deletion")
                                         : tr("Mark the left page for deletion (1); click again to keep it"));
    } else {
        deleteButton->setToolTip(deleteMarked && !savedMarked
                                         ? tr("The right page is marked for deletion; click again to keep it")
                                         : savedMarked && !deleteMarked
                                         ? tr("The right page is marked to keep (5); click to mark it for deletion")
                                         : tr("Mark the right page for deletion (2); click again to keep it"));
    }
}

void ComparePaneOverlay::reposition()
{
    if (pane == nullptr || layout() == nullptr) {
        return;
    }

    layout()->activate();
    adjustSize();

    constexpr int margin = 6;
    const int x = side == Side::Left ? pane->width() - width() - margin : margin;
    move(qMax(0, x), margin);
    raise();
}

bool ComparePaneOverlay::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == pane && (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
        updateTitleText();
        reposition();
    }

    return QWidget::eventFilter(watched, event);
}

void ComparePaneOverlay::applyTheme(const Theme &theme)
{
    if (titleLabel == nullptr) {
        return;
    }

    titleLabel->setStyleSheet(titleStyleSheet(theme, fontSizePx));

    // The bulb and the two rings are white, on the dark disc drawn by the button. The reader
    // is black and white, and an amber bulb or a red padlock stood out of the page.
    QColor linked(0xFF, 0xFF, 0xFF, 235);
    QColor unlinked(0xFF, 0xFF, 0xFF, 110);
    // The overlay creates the button itself, so the concrete type is known here; a cast avoids
    // giving the private button class a Q_OBJECT of its own.
    static_cast<PaneSlotButton *>(slot)->setColors(QColor(0xFF, 0xFF, 0xFF), linked, unlinked);
}

}
}
