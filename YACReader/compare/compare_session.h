#ifndef YACREADER_COMPARE_SESSION_H
#define YACREADER_COMPARE_SESSION_H

#include <QtGlobal>

namespace YACReader {
namespace Compare {

enum class Side {
    Left = 0,
    Right = 1
};

// Where the comparison view is. Off is a normal single-comic reader; Comparing shows both
// comics side by side, linked or not, with the page keys going to one of the panes.
enum class CompareMode {
    Off = 0,
    Comparing = 1
};

// What the two panes have to do after a page change or after (un)linking. A changed side is
// only reported when its page is not the one it already shows.
struct PageSync {
    bool leftChanged = false;
    bool rightChanged = false;
    int leftPage = 0;
    int rightPage = 0;
};

// The page-number policy of the comparison view, with no widget or image behind it, so it can
// be exercised without a window.
//
// Linked means the pages move together, keeping the difference they had when the link was
// turned on: turning a page on either one moves the other by the same amount, so a pair the
// user composed (page 5 against page 12) stays composed. Each pane keeps its own page count,
// so at the end of the shorter comic the other one stays on its own last page. Unlinked
// leaves every pane on the page the user put it on.
class CompareSession
{
public:
    static Side other(Side side);

    CompareMode mode() const;
    // Off -> Comparing. The control starts on the right pane, because the comic on the left is
    // the one the reader was already showing. `linked` is false for a comparison the user is
    // about to compose (Shift+P) and true when both comics are already chosen by the library;
    // a comparison that starts linked starts on the same page.
    void begin(bool linked = false);
    // Comparing: gives the keys to the other pane without touching the pages.
    void toggleActive();
    // Swaps the two comics. The control follows the active comic: the side that was controlled
    // before the swap is no longer controlled, so the keys and the bulb stay with the comic.
    // The pages swap with them, and so does the difference between them.
    void swap();
    // Any -> Off.
    void leave();

    void setPageCounts(int left, int right);
    int pageCount(Side side) const;
    int page(Side side) const;
    // Stores the page without moving the other pane, clamped to the pane's own page count.
    void setPage(Side side, int page);

    bool isLinked() const;
    // How far ahead of the right pane the left one is. Zero while unlinked.
    int pageDifference() const;
    // Turning the link on or off only changes what the next page turn does: it never moves a
    // page by itself. Linking remembers the difference the two pages have at that moment, so
    // the pair the user composed is kept, not replaced by an equal page number.
    PageSync setLinked(bool linked);
    // Moves both panes to `side`'s page. Used when a comparison opens linked, where the two
    // comics are already on the same page and the difference is zero.
    PageSync alignToSide(Side side);
    // Moves the pane that is not `side` so the remembered difference holds again. Used when a
    // pane has just been reloaded (a comic changed, one was deleted) and the two pages have to
    // meet again without pulling the page the user was reading.
    PageSync alignToAnchor(Side side);

    void setActiveSide(Side side);
    Side activeSide() const;

    // A page change the user made on `side` (key, wheel, go to page). The returned pages are
    // the ones the panes have to show afterwards.
    PageSync applyUserPageChange(Side side, int page);

private:
    int clamp(Side side, int page) const;
    void resetPages();

    CompareMode compareMode = CompareMode::Off;
    // Only meaningful while Comparing; a session that begins for the Shift+P entry is unlinked.
    bool linked = false;
    // leftPage - rightPage at the moment the link was turned on.
    int pageOffset = 0;
    Side active = Side::Left;
    int leftCount = 0;
    int rightCount = 0;
    int leftPage = 0;
    int rightPage = 0;
};

}
}

#endif // YACREADER_COMPARE_SESSION_H
