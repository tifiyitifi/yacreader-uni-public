#ifndef YACREADER_PANELS_FLOATING_PANEL_H
#define YACREADER_PANELS_FLOATING_PANEL_H

#include <QPoint>
#include <QPointF>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QWidget>

class QEvent;
class QGraphicsOpacityEffect;
class QHBoxLayout;
class QMouseEvent;
class QPropertyAnimation;
class QShowEvent;
class QHideEvent;
class QResizeEvent;

#include <functional>

namespace YACReader {
namespace Panels {

class FloatingPanel;

// The corner a panel takes when the reader has never put it anywhere.
enum class PanelCorner {
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight,
};

// A small widget whose only job is to drag what it belongs to: the title bar of
// a tool window, the head of a note, the title of a section being reordered. It
// takes the press itself, so Qt's implicit grab keeps sending it the moves and
// the release, and it reports the steps to whoever owns the drag.
//
// The steps are a small interface rather than a pointer to a panel, because a
// section title does not move a panel: it asks its window to move the section.
// `setTarget()` is the common case, a panel dragged by its own title.
class PanelDragHandle : public QWidget
{
    Q_OBJECT
public:
    using Step = std::function<void(const QPoint &)>;

    explicit PanelDragHandle(QWidget *parent = nullptr);

    // Drags `panel`: the three steps and the double click that gives the
    // default place back.
    void setTarget(FloatingPanel *panel);
    FloatingPanel *target() const;

    // Whoever owns another kind of drag gives its four steps here. `reset` is
    // what a double click does.
    void setSteps(Step press, Step move, Step release, std::function<void()> reset);

    // The row inside the handle: a grip, a title, a status, whatever the panel
    // puts there. The handle adds no margin of its own.
    QHBoxLayout *contentLayout() const;

signals:
    void doubleClicked();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    FloatingPanel *panel = nullptr;
    QHBoxLayout *row = nullptr;
    Step pressStep;
    Step moveStep;
    Step releaseStep;
    std::function<void()> resetStep;
};

// A panel that floats over the page: a child of the reader, dragged with the
// pointer, kept inside the reader, and remembered between sessions.
//
// It owns the parts every floating panel had grown on its own: how the place is
// written (a share of the reader, or a point), the clamp that keeps the panel
// reachable, the double click that gives the default place back, the corner
// handle, and the fade while the pointer and the focus are away.
//
// Where a panel *belongs* stays with the panel: `defaultPosition()` and
// `positionForFraction()` are virtual, and a panel that follows the page rather
// than the reader calls `applyPosition()` instead of a fraction.
class FloatingPanel : public QWidget
{
    Q_OBJECT
public:
    explicit FloatingPanel(QWidget *parent = nullptr);
    ~FloatingPanel() override;

    // How the place is written. A fraction is what survives a window of another
    // size; a point is what a panel that follows the page needs.
    enum class Anchor {
        Fraction,
        Pixels,
    };

    // The key the place and the size are written under. An empty id (the
    // default of a panel built on its own) writes nothing.
    void setLayoutId(const QString &id);
    QString layoutId() const;

    void setAnchor(Anchor anchor);
    Anchor anchor() const;

    void setDefaultCorner(PanelCorner corner);
    PanelCorner defaultCorner() const;

    // 0 means "no limit". A panel that must not grow over the page sets a share
    // of the reader here, and an optional ceiling in pixels.
    void setMaximumSizeFraction(const QSizeF &fraction, int maximumWidth = 0);

    // The corner handle appears only when the panel may be resized.
    void setResizable(bool resizable);
    bool isResizable() const;

    // The fade is off unless a panel asks for it. The panel is opaque while the
    // pointer is over it or one of its children has the focus.
    void setFadeEnabled(bool enabled);
    bool isFadeEnabled() const;
    void setFadeOpacity(qreal opacity);
    qreal fadeOpacity() const;

    // Where the panel is. A negative fraction is the default place, and
    // `positionFraction()` answers (-1, -1) while the panel sits there.
    QPointF positionFraction() const;
    QPoint positionInParent() const;
    bool isAtDefaultPosition() const;

    // `fraction` is a share of the parent. A negative component means "the
    // default place", which stays the default over a resize instead of freezing
    // the corner of the window it was first laid out in.
    void applyPositionFraction(const QPointF &fraction);
    void applyPosition(const QPoint &position);

    // Reads the place the reader left, and falls back to the default place.
    // The size is restored separately: a panel that has not been sized opens at
    // the size its own layout needs.
    virtual void restorePosition();
    void storePosition();
    // Gives the default place back and forgets the stored one.
    void resetPosition();
    void clampToParent();

    void restoreSize();
    void storeSize();
    // Forgets the reader's size and returns to the size the layout needs.
    void resetSize();
    virtual QSize naturalSize() const;

    // The steps of a drag: what a PanelDragHandle calls, and what a test can
    // walk without a real pointer. `globalPosition` is where the pointer is.
    void beginDrag(const QPoint &globalPosition);
    void moveDrag(const QPoint &globalPosition);
    // Ends the drag, stores the place once and reports it. Without a move the
    // panel has not moved and nothing is written.
    void endDrag();
    bool isDragging() const;

    // Re-reads whether the pointer or the focus is on the panel. A tool that
    // changes what the panel shows calls it instead of waiting for a pointer
    // move.
    void updateFade();

signals:
    // The reader moved the panel, or reset it. The fraction is relative to the
    // reader and is what the caller stores; a default place is (-1, -1).
    void positionChanged(const QPointF &fraction);
    // The panel was shown or hidden, so a menu that ticks it stays in step.
    void visibilityChanged(bool visible);
    // The panel asked to be closed. The window that owns it hides it and
    // unticks the menu entry; the panel never closes itself.
    void closeRequested();

protected:
    virtual QPoint defaultPosition() const;
    virtual QPoint positionForFraction(const QPointF &fraction) const;
    virtual QPointF fractionForPosition(const QPoint &position) const;

    // Opaque while the pointer is over it or one of its children has the focus.
    void placeGrip();

    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    void installParentFilter(QWidget *parent);
    void reapplyPlacement();
    QSize maximumSizeInParent() const;

    QString layoutIdValue;
    Anchor anchorValue = Anchor::Fraction;
    PanelCorner corner = PanelCorner::TopRight;
    QWidget *parentFiltered = nullptr;
    QWidget *grip = nullptr;
    QGraphicsOpacityEffect *opacityEffect = nullptr;
    QPropertyAnimation *fadeAnimation = nullptr;

    QSizeF maximumFraction;
    int maximumWidthPixels = 0;

    QPoint pressGlobal;
    QPoint dragStart;
    QPointF fractionValue = QPointF(-1, -1);
    bool pressed = false;
    bool dragging = false;
    bool atDefaultPosition = true;
    bool resizable = false;
    bool fadeEnabled = false;
    qreal storedFadeOpacity = 0.55;
};

} // namespace Panels
} // namespace YACReader

#endif // YACREADER_PANELS_FLOATING_PANEL_H
