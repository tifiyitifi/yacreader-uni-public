#include "compare_session.h"

namespace YACReader {
namespace Compare {

Side CompareSession::other(Side side)
{
    return side == Side::Left ? Side::Right : Side::Left;
}

CompareMode CompareSession::mode() const
{
    return compareMode;
}

void CompareSession::resetPages()
{
    leftCount = 0;
    rightCount = 0;
    leftPage = 0;
    rightPage = 0;
}

void CompareSession::begin(bool linked)
{
    compareMode = CompareMode::Comparing;
    // A comparison the user composes starts unlinked: the second comic can be changed right
    // away, and Shift+L ties the pages once both comics are chosen.
    this->linked = linked;
    // The comics of a comparison that starts linked are already on the same page.
    pageOffset = 0;
    // The reader was showing the left comic, so the other pane is the one the user came to
    // operate: the keys start there.
    active = Side::Right;
    resetPages();
}

void CompareSession::toggleActive()
{
    active = other(active);
}

void CompareSession::swap()
{
    qSwap(leftPage, rightPage);
    qSwap(leftCount, rightCount);
    // What is controlled is the comic, not the half of the window: when the active comic moves
    // to the other pane, the keyboard and the bulb go with it.
    active = other(active);
    // The pages changed sides, so the left pane is now as far ahead as the right one was.
    pageOffset = -pageOffset;
}

void CompareSession::leave()
{
    compareMode = CompareMode::Off;
    linked = false;
    pageOffset = 0;
    active = Side::Left;
    resetPages();
}

void CompareSession::setPageCounts(int left, int right)
{
    leftCount = qMax(0, left);
    rightCount = qMax(0, right);
    leftPage = clamp(Side::Left, leftPage);
    rightPage = clamp(Side::Right, rightPage);
}

int CompareSession::pageCount(Side side) const
{
    return side == Side::Left ? leftCount : rightCount;
}

int CompareSession::page(Side side) const
{
    return side == Side::Left ? leftPage : rightPage;
}

void CompareSession::setPage(Side side, int page)
{
    if (side == Side::Left) {
        leftPage = clamp(Side::Left, page);
    } else {
        rightPage = clamp(Side::Right, page);
    }
}

bool CompareSession::isLinked() const
{
    return linked;
}

int CompareSession::pageDifference() const
{
    return pageOffset;
}

PageSync CompareSession::setLinked(bool value)
{
    // The link decides what the next page turn does, not where the panes are now: linking two
    // pages the user chose on purpose leaves them where they are and remembers how far apart
    // they are.
    linked = value;
    pageOffset = linked ? leftPage - rightPage : 0;
    return PageSync();
}

PageSync CompareSession::alignToSide(Side side)
{
    const int target = page(side);
    leftPage = clamp(Side::Left, target);
    rightPage = clamp(Side::Right, target);
    pageOffset = leftPage - rightPage;

    PageSync sync;
    sync.leftPage = leftPage;
    sync.rightPage = rightPage;
    sync.leftChanged = true;
    sync.rightChanged = true;
    return sync;
}

PageSync CompareSession::alignToAnchor(Side side)
{
    PageSync sync;

    // The anchor keeps its page; the other one moves so the remembered difference holds again.
    if (side == Side::Left) {
        const int target = clamp(Side::Right, leftPage - pageOffset);
        if (target != rightPage) {
            rightPage = target;
            sync.rightChanged = true;
            sync.rightPage = target;
        }
    } else {
        const int target = clamp(Side::Left, rightPage + pageOffset);
        if (target != leftPage) {
            leftPage = target;
            sync.leftChanged = true;
            sync.leftPage = target;
        }
    }

    return sync;
}

void CompareSession::setActiveSide(Side side)
{
    active = side;
}

Side CompareSession::activeSide() const
{
    return active;
}

PageSync CompareSession::applyUserPageChange(Side side, int page)
{
    // Note: this does not move the control. A page can change without the user asking for it
    // (a comic that has just loaded reports its opening page), and that must not take the
    // keyboard away from the pane the user is on.
    if (side == Side::Left) {
        leftPage = clamp(Side::Left, page);
    } else {
        rightPage = clamp(Side::Right, page);
    }

    PageSync sync;
    if (!linked)
        return sync;

    // The two panes keep the difference they had when the link was turned on; the other one
    // follows by the same amount, clamped to its own count.
    if (side == Side::Left) {
        const int target = clamp(Side::Right, leftPage - pageOffset);
        if (target != rightPage) {
            rightPage = target;
            sync.rightChanged = true;
            sync.rightPage = target;
        }
    } else {
        const int target = clamp(Side::Left, rightPage + pageOffset);
        if (target != leftPage) {
            leftPage = target;
            sync.leftChanged = true;
            sync.leftPage = target;
        }
    }

    return sync;
}

int CompareSession::clamp(Side side, int page) const
{
    const int count = pageCount(side);
    if (count <= 0) {
        return 0;
    }
    return qBound(0, page, count - 1);
}

}
}
