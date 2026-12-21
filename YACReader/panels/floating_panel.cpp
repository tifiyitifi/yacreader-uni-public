#include "floating_panel.h"

#include "panel_layout_store.h"

#include <QApplication>
#include <QCursor>
#include <QEvent>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QResizeEvent>
#include <QShowEvent>

#include <functional>

namespace YACReader {
namespace Panels {

namespace {

constexpr int kMargin = 8;
constexpr int kGripSize = 18;
constexpr int kDragThreshold = 6;
constexpr int kFadeDuration = 160;

// The resize handle of a floating panel. QSizeGrip resizes the top-level window
// it lives in, which for a child panel is the reader itself, so the panel
// carries a handle of its own: it reports the drag and the panel decides the
// size.
class FloatingPanelGrip final : public QWidget
{
public:
    explicit FloatingPanelGrip(QWidget *parent)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("floatingPanelGrip"));
        setCursor(Qt::SizeFDiagCursor);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_TranslucentBackground);
        setToolTip(FloatingPanel::tr("Drag to resize the panel"));
        setFixedSize(kGripSize, kGripSize);
    }

    std::function<void(const QSize &, const QPoint &, bool)> onDrag;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(QPen(QColor(255, 255, 255, 120), 1.4, Qt::SolidLine, Qt::RoundCap));
        for (int line = 0; line < 3; ++line) {
            const int offset = 5 + line * 4;
            painter.drawLine(width() - offset, height() - 3, width() - 3, height() - offset);
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) {
            QWidget::mousePressEvent(event);
            return;
        }
        startSize = parentWidget()->size();
        start = event->globalPosition().toPoint();
        dragging = true;
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!dragging) {
            QWidget::mouseMoveEvent(event);
            return;
        }
        if (onDrag) {
            onDrag(startSize, event->globalPosition().toPoint() - start, false);
        }
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!dragging || event->button() != Qt::LeftButton) {
            QWidget::mouseReleaseEvent(event);
            return;
        }
        dragging = false;
        if (onDrag) {
            onDrag(startSize, event->globalPosition().toPoint() - start, true);
        }
        event->accept();
    }

private:
    QSize startSize;
    QPoint start;
    bool dragging = false;
};

} // namespace

PanelDragHandle::PanelDragHandle(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("panelDragHandle"));
    setCursor(Qt::OpenHandCursor);
    setAttribute(Qt::WA_StyledBackground, false);
    row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
}

void PanelDragHandle::setTarget(FloatingPanel *value)
{
    panel = value;
    if (panel == nullptr) {
        setSteps(nullptr, nullptr, nullptr, nullptr);
        return;
    }
    setSteps([this](const QPoint &global) { panel->beginDrag(global); },
             [this](const QPoint &global) { panel->moveDrag(global); },
             [this](const QPoint &global) {
                 Q_UNUSED(global);
                 panel->endDrag();
             },
             [this] {
                 panel->resetPosition();
                 emit panel->positionChanged(panel->positionFraction());
             });
}

FloatingPanel *PanelDragHandle::target() const
{
    return panel;
}

void PanelDragHandle::setSteps(Step press, Step move, Step release, std::function<void()> reset)
{
    if (press == nullptr) {
        panel = nullptr;
    }
    pressStep = std::move(press);
    moveStep = std::move(move);
    releaseStep = std::move(release);
    resetStep = std::move(reset);
}

QHBoxLayout *PanelDragHandle::contentLayout() const
{
    return row;
}

void PanelDragHandle::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    if (pressStep) {
        pressStep(event->globalPosition().toPoint());
    }
    event->accept();
}

void PanelDragHandle::mouseMoveEvent(QMouseEvent *event)
{
    if (moveStep) {
        moveStep(event->globalPosition().toPoint());
    }
    event->accept();
}

void PanelDragHandle::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && releaseStep) {
        releaseStep(event->globalPosition().toPoint());
    }
    event->accept();
}

void PanelDragHandle::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mouseDoubleClickEvent(event);
        return;
    }
    if (resetStep) {
        resetStep();
    }
    emit doubleClicked();
    event->accept();
}

void PanelDragHandle::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    // The handle is a surface, not a frame: the panel underneath shows through.
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(QColor(255, 255, 255, 120), 1.4, Qt::SolidLine, Qt::RoundCap));
    // Four small lines in the left margin are the grip the reader takes hold of.
    for (int line = 0; line < 3; ++line) {
        const int y = height() / 2 - 4 + line * 4;
        painter.drawLine(5, y, 7, y);
    }
}

FloatingPanel::FloatingPanel(QWidget *parent)
    : QWidget(parent)
{
    // The panel is a child of the viewer, and the viewer owns the page's drag
    // cursor and blanks it when the pointer rests. An explicit arrow at the root
    // keeps the page's cursor out of the panel; the affordances that want another
    // one set it themselves (the drag handle, a section header, the help label).
    setCursor(Qt::ArrowCursor);
}

FloatingPanel::~FloatingPanel()
{
    if (parentFiltered != nullptr) {
        parentFiltered->removeEventFilter(this);
    }
}

void FloatingPanel::setLayoutId(const QString &id)
{
    layoutIdValue = id;
}

QString FloatingPanel::layoutId() const
{
    return layoutIdValue;
}

void FloatingPanel::setAnchor(Anchor anchor)
{
    anchorValue = anchor;
}

FloatingPanel::Anchor FloatingPanel::anchor() const
{
    return anchorValue;
}

void FloatingPanel::setDefaultCorner(PanelCorner value)
{
    corner = value;
}

PanelCorner FloatingPanel::defaultCorner() const
{
    return corner;
}

void FloatingPanel::setMaximumSizeFraction(const QSizeF &fraction, int maximumWidth)
{
    maximumFraction = fraction;
    maximumWidthPixels = maximumWidth;
}

void FloatingPanel::setResizable(bool value)
{
    if (resizable == value) {
        return;
    }
    resizable = value;
    if (resizable && grip == nullptr) {
        auto *handle = new FloatingPanelGrip(this);
        handle->onDrag = [this](const QSize &startSize, const QPoint &delta, bool finished) {
            const QSize maximum = maximumSizeInParent();
            const int maxWidth = maximum.isValid() ? qMax(minimumWidth(), maximum.width()) : QWIDGETSIZE_MAX;
            const int maxHeight = maximum.isValid() ? qMax(minimumHeight(), maximum.height()) : QWIDGETSIZE_MAX;
            resize(qBound(minimumWidth(), startSize.width() + delta.x(), maxWidth),
                   qBound(minimumHeight(), startSize.height() + delta.y(), maxHeight));
            if (finished) {
                storeSize();
            }
        };
        grip = handle;
        placeGrip();
    } else if (!resizable && grip != nullptr) {
        grip->deleteLater();
        grip = nullptr;
    }
}

bool FloatingPanel::isResizable() const
{
    return resizable;
}

void FloatingPanel::setFadeEnabled(bool enabled)
{
    if (fadeEnabled == enabled) {
        return;
    }
    fadeEnabled = enabled;
    if (fadeEnabled && opacityEffect == nullptr) {
        opacityEffect = new QGraphicsOpacityEffect(this);
        opacityEffect->setOpacity(1.0);
        setGraphicsEffect(opacityEffect);
        fadeAnimation = new QPropertyAnimation(opacityEffect, "opacity", this);
        fadeAnimation->setDuration(kFadeDuration);
    }
    updateFade();
}

bool FloatingPanel::isFadeEnabled() const
{
    return fadeEnabled;
}

void FloatingPanel::setFadeOpacity(qreal opacity)
{
    storedFadeOpacity = qBound(0.0, opacity, 1.0);
    updateFade();
}

qreal FloatingPanel::fadeOpacity() const
{
    return storedFadeOpacity;
}

QPointF FloatingPanel::positionFraction() const
{
    if (atDefaultPosition) {
        return QPointF(-1, -1);
    }
    if (fractionValue.x() >= 0 && fractionValue.y() >= 0) {
        return fractionValue;
    }
    return fractionForPosition(pos());
}

QPoint FloatingPanel::positionInParent() const
{
    return pos();
}

bool FloatingPanel::isAtDefaultPosition() const
{
    return atDefaultPosition;
}

void FloatingPanel::applyPositionFraction(const QPointF &fraction)
{
    if (parentWidget() == nullptr) {
        return;
    }
    atDefaultPosition = fraction.x() < 0 || fraction.y() < 0;
    if (atDefaultPosition) {
        fractionValue = QPointF(-1, -1);
        move(defaultPosition());
    } else {
        fractionValue = fraction;
        move(positionForFraction(fraction));
    }
    clampToParent();
}

void FloatingPanel::applyPosition(const QPoint &position)
{
    atDefaultPosition = false;
    move(position);
    clampToParent();
    fractionValue = fractionForPosition(pos());
}

void FloatingPanel::restorePosition()
{
    const PanelLayoutStore &store = PanelLayoutStore::shared();
    if (store.settings() != nullptr && store.hasPosition(layoutIdValue)) {
        if (anchorValue == Anchor::Fraction) {
            const QPointF fraction = store.positionFraction(layoutIdValue);
            if (fraction.x() >= 0 && fraction.y() >= 0) {
                applyPositionFraction(fraction);
                return;
            }
        } else {
            const QPoint point = store.positionPoint(layoutIdValue);
            if (point.x() >= 0 && point.y() >= 0) {
                applyPosition(point);
                return;
            }
        }
        // A place stored in the other shape: honouring it beats dropping it.
        const QPointF fraction = store.positionFraction(layoutIdValue);
        if (fraction.x() >= 0 && fraction.y() >= 0) {
            applyPositionFraction(fraction);
            return;
        }
        const QPoint point = store.positionPoint(layoutIdValue);
        if (point.x() >= 0 && point.y() >= 0) {
            applyPosition(point);
            return;
        }
    }
    resetPosition();
}

void FloatingPanel::storePosition()
{
    PanelLayoutStore &store = PanelLayoutStore::shared();
    if (atDefaultPosition) {
        store.clearPosition(layoutIdValue);
        return;
    }
    if (anchorValue == Anchor::Fraction) {
        store.setPositionFraction(layoutIdValue, positionFraction());
    } else {
        store.setPositionPoint(layoutIdValue, pos());
    }
}

void FloatingPanel::resetPosition()
{
    atDefaultPosition = true;
    PanelLayoutStore::shared().clearPosition(layoutIdValue);
    applyPositionFraction(QPointF(-1, -1));
}

void FloatingPanel::clampToParent()
{
    if (parentWidget() == nullptr) {
        return;
    }
    const QRect area = parentWidget()->rect();
    const QSize maximum = maximumSizeInParent();
    if (maximum.isValid() && (width() > maximum.width() || height() > maximum.height())) {
        resize(qMin(width(), maximum.width()), qMin(height(), maximum.height()));
    }
    const int x = qBound(0, pos().x(), qMax(0, area.width() - width()));
    const int y = qBound(0, pos().y(), qMax(0, area.height() - height()));
    move(x, y);
}

void FloatingPanel::restoreSize()
{
    PanelLayoutStore &store = PanelLayoutStore::shared();
    QSize wanted = store.settings() != nullptr && store.hasSize(layoutIdValue) ? store.size(layoutIdValue)
                                                                               : naturalSize();
    if (!wanted.isValid()) {
        return;
    }
    const QSize maximum = maximumSizeInParent();
    if (maximum.isValid()) {
        wanted = wanted.boundedTo(maximum);
    }
    resize(wanted.expandedTo(minimumSize()));
}

void FloatingPanel::storeSize()
{
    if (width() < minimumWidth() || height() < minimumHeight()) {
        return;
    }
    PanelLayoutStore::shared().setSize(layoutIdValue, size());
}

void FloatingPanel::resetSize()
{
    PanelLayoutStore::shared().clearSize(layoutIdValue);
    resize(naturalSize());
    if (atDefaultPosition) {
        // A panel at its default corner stays at the corner of the new size.
        applyPositionFraction(QPointF(-1, -1));
    }
}

QSize FloatingPanel::naturalSize() const
{
    QSize hint = layout() != nullptr ? layout()->sizeHint() : sizeHint();
    return hint.expandedTo(minimumSize());
}

void FloatingPanel::beginDrag(const QPoint &globalPosition)
{
    pressGlobal = globalPosition;
    dragStart = pos();
    pressed = true;
    dragging = false;
}

void FloatingPanel::moveDrag(const QPoint &globalPosition)
{
    if (!pressed) {
        return;
    }
    const QPoint delta = globalPosition - pressGlobal;
    if (!dragging && delta.manhattanLength() < kDragThreshold) {
        return;
    }
    dragging = true;
    atDefaultPosition = false;
    move(dragStart + delta);
    clampToParent();
    fractionValue = fractionForPosition(pos());
}

void FloatingPanel::endDrag()
{
    pressed = false;
    if (!dragging) {
        return;
    }
    dragging = false;
    clampToParent();
    fractionValue = fractionForPosition(pos());
    storePosition();
    emit positionChanged(positionFraction());
}

bool FloatingPanel::isDragging() const
{
    return dragging;
}

QPoint FloatingPanel::defaultPosition() const
{
    if (parentWidget() == nullptr) {
        return pos();
    }
    const QRect area = parentWidget()->rect();
    // The default corner keeps its margin, but a panel that grew while it sat
    // there must not hang out of the reader: the place is clamped to the area,
    // exactly like a stored fraction is when it is applied (X36).
    const int top = qBound(0, area.height() * 9 / 100, qMax(0, area.height() - height()));
    const int bottom = qMax(0, area.height() - height() - kMargin);
    const int left = kMargin;
    // A reader narrower than the panel and the margin has no place to the right of it: the
    // corner is the left edge (0), never a negative point the panel would be moved to.
    const int right = qMax(0, area.width() - width() - kMargin);
    switch (corner) {
    case PanelCorner::TopLeft:
        return QPoint(left, top);
    case PanelCorner::TopRight:
        return QPoint(right, top);
    case PanelCorner::BottomLeft:
        return QPoint(left, bottom);
    case PanelCorner::BottomRight:
        return QPoint(right, bottom);
    }
    return QPoint(right, top);
}

QPoint FloatingPanel::positionForFraction(const QPointF &fraction) const
{
    if (parentWidget() == nullptr) {
        return pos();
    }
    return QPoint(qRound(fraction.x() * parentWidget()->width()),
                  qRound(fraction.y() * parentWidget()->height()));
}

QPointF FloatingPanel::fractionForPosition(const QPoint &position) const
{
    if (parentWidget() == nullptr || parentWidget()->width() <= 0 || parentWidget()->height() <= 0) {
        return QPointF(0, 0);
    }
    return QPointF(static_cast<qreal>(position.x()) / parentWidget()->width(),
                   static_cast<qreal>(position.y()) / parentWidget()->height());
}

QSize FloatingPanel::maximumSizeInParent() const
{
    if (parentWidget() == nullptr || maximumFraction.width() <= 0 || maximumFraction.height() <= 0) {
        return QSize();
    }
    const QRect area = parentWidget()->rect();
    int width = qMax(minimumWidth(), qRound(area.width() * maximumFraction.width()));
    if (maximumWidthPixels > 0) {
        width = qMin(width, maximumWidthPixels);
    }
    const int height = qMax(minimumHeight(), qRound(area.height() * maximumFraction.height()));
    return QSize(width, height);
}

void FloatingPanel::updateFade()
{
    if (opacityEffect == nullptr) {
        return;
    }
    const bool overPanel = rect().contains(mapFromGlobal(QCursor::pos()));
    const QWidget *focus = QApplication::focusWidget();
    const bool active = overPanel || hasFocus() || (focus != nullptr && isAncestorOf(focus));
    const qreal target = (fadeEnabled && !active) ? storedFadeOpacity : 1.0;

    if (fadeAnimation != nullptr) {
        fadeAnimation->stop();
        fadeAnimation->setStartValue(opacityEffect->opacity());
        fadeAnimation->setEndValue(target);
        fadeAnimation->start();
    } else {
        opacityEffect->setOpacity(target);
    }
}

void FloatingPanel::placeGrip()
{
    if (grip == nullptr) {
        return;
    }
    grip->move(width() - grip->width() - 4, height() - grip->height() - 4);
    grip->raise();
}

bool FloatingPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentFiltered && event->type() == QEvent::Resize) {
        reapplyPlacement();
    }
    return QWidget::eventFilter(watched, event);
}

void FloatingPanel::reapplyPlacement()
{
    if (atDefaultPosition) {
        // The default place follows the edge it is pinned to.
        applyPositionFraction(QPointF(-1, -1));
        return;
    }
    if (anchorValue == Anchor::Fraction) {
        // A share of the reader means the same relative place in the new size.
        applyPositionFraction(fractionValue);
        return;
    }
    // A point belongs to the page, not to the window: it keeps its pixel place.
    clampToParent();
}

void FloatingPanel::installParentFilter(QWidget *parent)
{
    if (parentFiltered == parent) {
        return;
    }
    if (parentFiltered != nullptr) {
        parentFiltered->removeEventFilter(this);
    }
    parentFiltered = parent;
    if (parentFiltered != nullptr) {
        parentFiltered->installEventFilter(this);
    }
}

void FloatingPanel::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::ParentChange) {
        installParentFilter(parentWidget());
    }
}

void FloatingPanel::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    placeGrip();
    if (atDefaultPosition) {
        // The default place is a corner, so a panel that grows or shrinks (a
        // folded block, a longer line) keeps the margin it has from that corner
        // instead of growing past it or drifting away from it.
        move(defaultPosition());
        // The corner itself is clamped now; this also covers a panel grown wider than the
        // reader, which no corner can keep inside.
        clampToParent();
    }
}

void FloatingPanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    // A reader smaller than the panel: shrink it to what fits rather than leave
    // controls outside the visible panel. The stored size is not touched.
    const QSize maximum = maximumSizeInParent();
    if (maximum.isValid() && (width() > maximum.width() || height() > maximum.height())) {
        resize(qMin(width(), maximum.width()), qMin(height(), maximum.height()));
    }
    installParentFilter(parentWidget());
    placeGrip();
    updateFade();
    emit visibilityChanged(true);
}

void FloatingPanel::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    emit visibilityChanged(false);
}

void FloatingPanel::enterEvent(QEnterEvent *event)
{
    QWidget::enterEvent(event);
    updateFade();
}

void FloatingPanel::leaveEvent(QEvent *event)
{
    QWidget::leaveEvent(event);
    updateFade();
}

void FloatingPanel::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        beginDrag(event->globalPosition().toPoint());
        event->accept();
        return;
    }
    setFocus(Qt::MouseFocusReason);
    QWidget::mousePressEvent(event);
}

void FloatingPanel::mouseMoveEvent(QMouseEvent *event)
{
    if (pressed) {
        moveDrag(event->globalPosition().toPoint());
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void FloatingPanel::mouseReleaseEvent(QMouseEvent *event)
{
    if (pressed && event->button() == Qt::LeftButton) {
        endDrag();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void FloatingPanel::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        resetPosition();
        emit positionChanged(positionFraction());
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

} // namespace Panels
} // namespace YACReader
