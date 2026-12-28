#ifndef YACREADER_COMPARE_PANE_OVERLAY_H
#define YACREADER_COMPARE_PANE_OVERLAY_H

#include "compare_session.h"
#include "themable.h"

#include <QWidget>

class QAbstractButton;
class QLabel;
class Viewer;

namespace YACReader {
namespace Compare {

// The strip over the inner top corner of a comparison pane, in two rows: the comic's title
// on the first one, the slot that says what this pane is doing on the second one. The pane
// receiving the keys wears a lit bulb there; the other one wears the two rings of the link,
// interlocked while the pages are linked and apart when they are not. The slot swaps its
// drawing with the control, so no pane ever shows two icons at once.
//
// Under the slot, when the duplicate comparison asks for it, a larger picture marks the page of
// this pane: the page as it is means it stays, the same picture with a cross means it is marked
// for deletion. It is separate from the slot because it is about the page, not about which pane
// has the keys, and it toggles the same mark as the panel's `1` and `2`.
//
// It is an overlay on the pane, not a toolbar slot, so it follows the divider when the
// splitter is dragged. The title row keeps its height when the title is empty, which is how
// the pane leaves room for the window-level title of a same-comic comparison.
class ComparePaneOverlay : public QWidget, protected Themable
{
    Q_OBJECT
public:
    ComparePaneOverlay(Viewer *pane, Side side);

    void setTitle(const QString &title);
    // Lit bulb = this pane has the keys. The other pane shows the link state on its second row.
    void setState(bool active, bool linked);
    void setSlotVisible(bool visible);
    // The page mark of the duplicate comparison: shown only while there is a pair of books to
    // mark, and pressed while this pane's page is marked for deletion.
    void setDeleteVisible(bool visible);
    void setDeleteMarked(bool marked);
    void setSavedMarked(bool saved);
    void reposition();

    // Shared with the window-level title of a same-comic comparison, so the two cannot drift
    // apart in font size, colour or background.
    static int titleFontPixelSize(const QWidget *reference);
    static int titleRowHeight(int fontPixelSize);
    static QString titleStyleSheet(const Theme &theme, int fontPixelSize);

signals:
    // The bulb was clicked: this pane wants the keyboard.
    void activateRequested();
    // The link icon was clicked: the pages have to be linked or unlinked.
    void linkToggleRequested();
    // The picture was clicked: the page of this pane has to be marked or unmarked.
    void deleteMarkRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void applyTheme(const Theme &theme) override;

private:
    void updateTitleText();
    void updateToolTip();
    void updateDeleteToolTip();
    void updateMark();

    Viewer *pane = nullptr;
    Side side = Side::Left;
    QLabel *titleLabel = nullptr;
    QAbstractButton *slot = nullptr;
    QAbstractButton *deleteButton = nullptr;
    QString fullTitle;
    int fontSizePx = 13;
    bool slotActive = true;
    bool slotLinked = true;
    // What the slot showed when the mouse went down. A click decides from this and not from the
    // state at release, which another event can have changed while the button was held.
    bool slotPressedWasBulb = true;
    bool slotHasPress = false;
    bool deleteMarked = false;
    bool savedMarked = false;
};

}
}

#endif // YACREADER_COMPARE_PANE_OVERLAY_H
