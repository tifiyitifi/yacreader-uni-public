#ifndef YACREADER_COMPARE_CONTROLLER_H
#define YACREADER_COMPARE_CONTROLLER_H

#include "compare_session.h"

#include <QMetaType>
#include <QObject>
#include <QPointer>
#include <QVector>

#include <optional>

class Viewer;

namespace YACReader {
namespace Compare {

// Keeps two Viewer panes on the same page number when the link is on, and lets each one be
// turned on its own when it is off. It also mirrors zoom and rotation so the two pages stay
// comparable.
//
// The controller owns no layout: the panes are given to it already parented. It listens to
// each pane's page changes instead of intercepting the keys, so every way of turning a page
// (keys, wheel, go to page, bookmarks) is followed the same way.
class CompareController : public QObject
{
    Q_OBJECT
public:
    CompareController(Viewer *left, Viewer *right, QObject *parent = nullptr);

    // Starts following the panes and gives the keys to the right one. Both comics have to be
    // opening or open. `linked` ties the pages from the start; the Shift+P entry leaves it off.
    void begin(bool linked = false);
    // Swaps the comics; the control follows the active comic to the other pane.
    void swap();
    // Leaves the comparison altogether.
    void leave();
    bool isActive() const;
    CompareMode mode() const;

    // Stops following while the window reloads both panes by itself (swap), so the pages the
    // reload sets are not taken for pages the user turned.
    void beginReload();
    void endReload();

    // Called when either comic has just finished telling its page count.
    void refresh();
    // Refreshes like refresh(), but the linked page comes from `anchor` instead of the active
    // side. After the window reloads one pane (a comic change, a deletion), the other one must
    // not be pulled to the new comic's saved page.
    void refreshAnchoredTo(Side anchor);

    // compare-dupl: moves the two panes to the two pages of a pair. The link is what a page
    // turn does next; a pair is one page of each book, so it is applied to both sides here
    // and the other pane is never dragged along.
    void showPair(int leftPage, int rightPage);

    bool isLinked() const;
    void setLinked(bool linked);

    Side activeSide() const;
    void setActiveSide(Side side);

    int page(Side side) const;
    int pageCount(Side side) const;

public slots:
    void rotateLeft();
    void rotateRight();

signals:
    void stateChanged();
    void linkChanged(bool linked);
    void activeSideChanged(YACReader::Compare::Side side);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    Viewer *viewer(Side side) const;
    Side sideOf(const Viewer *viewer) const;
    bool ready() const;

    void watch(Viewer *pane);
    void unwatch(Viewer *pane);
    // The objects `watch()` installed the filter on. They are remembered instead
    // of being read back from the pane: the widget under the pane changes, and
    // the one that was current when the filter went on is the one to clean.
    QVector<QPointer<QObject>> &watchedWidgets(const Viewer *pane);

    void activate();
    void deactivate();

    void onPageChanged(Side side, int page);
    void onZoomUpdated(Side side, int zoom);
    void apply(const PageSync &sync);

    Viewer *left = nullptr;
    Viewer *right = nullptr;
    CompareSession session;
    bool active = false;
    // Set while the controller itself is moving a pane, so the change it causes is not
    // mistaken for a page the user turned.
    bool applying = false;
    bool syncingZoom = false;
    // The side whose page wins once both panes know their page count: a comparison that opens
    // linked aligns to the left page (the right comic's saved page must not pull it away), and
    // a pane that has just been reloaded aligns to the one that did not change. Turning the
    // link on by hand clears it: the user's pages are the ones to keep.
    std::optional<Side> pendingAnchor;
    QVector<QPointer<QObject>> leftWatched;
    QVector<QPointer<QObject>> rightWatched;
};

}
}

Q_DECLARE_METATYPE(YACReader::Compare::Side)

#endif // YACREADER_COMPARE_CONTROLLER_H
