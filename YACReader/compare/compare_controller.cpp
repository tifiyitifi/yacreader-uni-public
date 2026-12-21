#include "compare_controller.h"

#include "viewer.h"

#include <QApplication>
#include <QEvent>
#include <QScrollBar>

namespace YACReader {
namespace Compare {

CompareController::CompareController(Viewer *left, Viewer *right, QObject *parent)
    : QObject(parent), left(left), right(right)
{
    connect(left, &Viewer::currentPageChanged, this, [this](int page) { onPageChanged(Side::Left, page); });
    connect(right, &Viewer::currentPageChanged, this, [this](int page) { onPageChanged(Side::Right, page); });
    connect(left, &Viewer::zoomUpdated, this, [this](int zoom) { onZoomUpdated(Side::Left, zoom); });
    connect(right, &Viewer::zoomUpdated, this, [this](int zoom) { onZoomUpdated(Side::Right, zoom); });
    connect(left, &Viewer::comicLoaded, this, &CompareController::refresh);
    connect(right, &Viewer::comicLoaded, this, &CompareController::refresh);

    // The widget that receives the clicks changes with the state of the pane (page, loading
    // label, continuous strip). Follow it, or a click on the page never reaches the filter.
    for (Viewer *pane : { left, right }) {
        connect(pane, &Viewer::activeWidgetChanged, this, [this, pane] {
            if (!active) {
                return;
            }
            unwatch(pane);
            watch(pane);
        });
    }
}

Viewer *CompareController::viewer(Side side) const
{
    return side == Side::Left ? left : right;
}

Side CompareController::sideOf(const Viewer *pane) const
{
    return pane == right ? Side::Right : Side::Left;
}

bool CompareController::isActive() const
{
    return active;
}

CompareMode CompareController::mode() const
{
    return session.mode();
}

bool CompareController::isLinked() const
{
    return session.isLinked();
}

Side CompareController::activeSide() const
{
    return session.activeSide();
}

int CompareController::page(Side side) const
{
    return session.page(side);
}

int CompareController::pageCount(Side side) const
{
    return session.pageCount(side);
}

bool CompareController::ready() const
{
    return left->numPages() > 0 && right->numPages() > 0;
}

void CompareController::activate()
{
    if (active) {
        return;
    }

    active = true;
    for (Viewer *pane : { left, right }) {
        watch(pane);
    }
}

QVector<QPointer<QObject>> &CompareController::watchedWidgets(const Viewer *pane)
{
    return pane == right ? rightWatched : leftWatched;
}

void CompareController::watch(Viewer *pane)
{
    // The pane may have shown another widget since the last call, and that one
    // already has the filter: take the old set out before the new one goes on.
    unwatch(pane);

    QVector<QPointer<QObject>> &objects = watchedWidgets(pane);
    const auto add = [this, &objects](QObject *object) {
        if (object == nullptr) {
            return;
        }
        for (const QPointer<QObject> &existing : objects) {
            if (existing == object) {
                return;
            }
        }
        object->installEventFilter(this);
        objects.append(object);
    };
    add(pane);
    add(pane->viewport());
    // The page (or the loading label, or the continuous strip) is the widget that receives
    // the click: the viewport only sees it when the child does not take it.
    add(pane->widget());
    // Dragging a scrollbar is also a way to take the pane: the press goes to the scrollbar,
    // not to the viewer, so it has to be watched too.
    add(pane->verticalScrollBar());
    add(pane->horizontalScrollBar());
}

void CompareController::unwatch(Viewer *pane)
{
    QVector<QPointer<QObject>> &objects = watchedWidgets(pane);
    for (const QPointer<QObject> &object : objects) {
        if (object != nullptr) {
            object->removeEventFilter(this);
        }
    }
    objects.clear();
}

void CompareController::deactivate()
{
    if (!active) {
        return;
    }

    active = false;
    for (Viewer *pane : { left, right }) {
        unwatch(pane);
    }
}

void CompareController::begin(bool linked)
{
    session.begin(linked);
    activate();
    // Only a comparison that starts linked needs the left page to win over the right comic's
    // saved page; a comparison that starts unlinked has nothing to anchor yet.
    pendingAnchor = session.isLinked() ? std::optional<Side>(Side::Left) : std::nullopt;
    refresh();
}

void CompareController::swap()
{
    const Side before = session.activeSide();
    session.swap();
    if (session.activeSide() != before) {
        emit activeSideChanged(session.activeSide());
    }
    emit stateChanged();
}

void CompareController::leave()
{
    deactivate();
    session.leave();
    emit stateChanged();
}

void CompareController::beginReload()
{
    deactivate();
}

void CompareController::endReload()
{
    activate();
}

void CompareController::refresh()
{
    if (!active) {
        return;
    }

    applying = true;
    session.setPageCounts(left->numPages(), right->numPages());
    // A pane without a comic has no page to ask for: Render::getIndex() would dereference the
    // comic that is not there yet.
    if (left->numPages() > 0) {
        session.setPage(Side::Left, left->getCurrentPageNumber());
    }
    if (right->numPages() > 0) {
        session.setPage(Side::Right, right->getCurrentPageNumber());
    }
    applying = false;

    if (ready() && session.isLinked() && pendingAnchor.has_value()) {
        const Side anchor = *pendingAnchor;
        pendingAnchor.reset();
        apply(session.alignToAnchor(anchor));
    }

    emit stateChanged();
}

void CompareController::refreshAnchoredTo(Side anchor)
{
    // The anchor is remembered instead of applied now: a reloaded pane usually still has no
    // page count, and the alignment has to happen once both panes are ready. An explicit link
    // change clears it, because then the user's pages are the ones to keep.
    if (session.isLinked()) {
        pendingAnchor = anchor;
    }
    refresh();
}

void CompareController::showPair(int leftPage, int rightPage)
{
    if (!active)
        return;

    const int leftCount = left->numPages();
    const int rightCount = right->numPages();
    if (leftCount <= 0 || rightCount <= 0)
        return;

    const int leftTarget = qBound(0, leftPage, leftCount - 1);
    const int rightTarget = qBound(0, rightPage, rightCount - 1);

    // `applying` keeps the page signals from being read as page turns: with the link on, the
    // first goTo() would otherwise drag the other pane to the same page.
    applying = true;
    session.setPage(Side::Left, leftTarget);
    session.setPage(Side::Right, rightTarget);
    if (left->getCurrentPageNumber() != leftTarget)
        left->goTo(static_cast<unsigned int>(leftTarget));
    if (right->getCurrentPageNumber() != rightTarget)
        right->goTo(static_cast<unsigned int>(rightTarget));
    applying = false;

    emit stateChanged();
}

void CompareController::setLinked(bool linked)
{
    if (session.isLinked() == linked) {
        return;
    }

    // Linking is a choice about the next page turn, not about the page on screen: no page is
    // moved here, and the start-of-comparison or reload anchor is dropped.
    pendingAnchor.reset();
    session.setLinked(linked);
    emit linkChanged(linked);
    emit stateChanged();
}

void CompareController::setActiveSide(Side side)
{
    const bool changed = session.activeSide() != side;
    session.setActiveSide(side);

    // Whatever moved the control (the key, a bulb, a click or the wheel) the keyboard has to
    // follow it, otherwise the next arrow key goes to the pane the user already left.
    if (Viewer *pane = viewer(side); pane != nullptr) {
        pane->setFocus(Qt::OtherFocusReason);
    }

    if (changed) {
        emit activeSideChanged(side);
        emit stateChanged();
    }
}

void CompareController::onPageChanged(Side side, int page)
{
    if (!active || applying) {
        return;
    }

    // A page can change without the user asking for it: a comic that has just loaded reports
    // the page it opened on, after the reload that the window started. Taking the control here
    // is what made a swap (or a comic change) lose the bulb to the pane that loaded last. The
    // control only moves on a click, the wheel, the focus, Shift+P and the swap.
    if (!ready()) {
        // The other comic is still opening: remember the page, but there is nothing to move
        // yet. refresh() aligns the two panes once both know their page count.
        session.setPage(side, page);
        emit stateChanged();
        return;
    }

    apply(session.applyUserPageChange(side, page));
    emit stateChanged();
}

void CompareController::onZoomUpdated(Side side, int zoom)
{
    if (!active || syncingZoom) {
        return;
    }

    Viewer *other = viewer(side == Side::Left ? Side::Right : Side::Left);
    if (other->getZoomFactor() == zoom) {
        return;
    }

    syncingZoom = true;
    other->setZoomFactor(zoom);
    if (other->numPages() > 0) {
        other->updatePage();
    }
    syncingZoom = false;
}

void CompareController::apply(const PageSync &sync)
{
    if (applying) {
        return;
    }

    applying = true;
    if (sync.leftChanged && left->numPages() > 0 && left->getCurrentPageNumber() != sync.leftPage) {
        left->goTo(static_cast<unsigned int>(sync.leftPage));
    }
    if (sync.rightChanged && right->numPages() > 0 && right->getCurrentPageNumber() != sync.rightPage) {
        right->goTo(static_cast<unsigned int>(sync.rightPage));
    }
    applying = false;
}

void CompareController::rotateLeft()
{
    left->rotateLeft();
    right->rotateLeft();
}

void CompareController::rotateRight()
{
    left->rotateRight();
    right->rotateRight();
}

bool CompareController::eventFilter(QObject *watched, QEvent *event)
{
    if (!active) {
        return QObject::eventFilter(watched, event);
    }

    switch (event->type()) {
    case QEvent::Wheel:
    case QEvent::MouseButtonPress:
    case QEvent::FocusIn: {
        // A real press gives the clicked pane the focus before the widget under the pointer
        // sees the click, and that focus says nothing more than the press that follows: the
        // press and the wheel below already name the pane the pointer went to. Taking the
        // control from a mouse focus would undo a click on the pane header while it is still
        // held down: the pane would become the active one on press, the link rings would turn
        // into a bulb, and the link itself would never toggle on release. The focus still moves
        // the control when the window asks for it (a pane that has just been shown or loaded).
        if (event->type() == QEvent::FocusIn && static_cast<QFocusEvent *>(event)->reason() == Qt::MouseFocusReason) {
            break;
        }

        // The filter is installed on the scroll areas, on their viewports, on the widget that
        // shows the page and on the scrollbars: resolve whichever of them was hit back to the
        // pane it belongs to.
        auto *pane = qobject_cast<Viewer *>(watched);
        for (QObject *parent = watched != nullptr ? watched->parent() : nullptr;
             pane == nullptr && parent != nullptr; parent = parent->parent()) {
            pane = qobject_cast<Viewer *>(parent);
        }
        if (pane == left || pane == right) {
            // A FocusIn can arrive late: a pane that was shown or reloaded asks for the focus,
            // and the window has already given it to the other one. Only the pane that still
            // has it may take the control.
            const QWidget *focused = QApplication::focusWidget();
            const bool stillFocused = pane == focused || (focused != nullptr && pane->isAncestorOf(focused));
            if (event->type() == QEvent::FocusIn && !stillFocused) {
                break;
            }

            setActiveSide(sideOf(pane));
        }
        break;
    }
    default:
        break;
    }

    return QObject::eventFilter(watched, event);
}

}
}
