#ifndef YACREADER_COMPARE_FRAME_OVERLAY_H
#define YACREADER_COMPARE_FRAME_OVERLAY_H

#include <QColor>
#include <QRect>
#include <QWidget>

namespace YACReader {
namespace Compare {

// The rectangle that names the pair on screen: one red box around the two pages when both
// panes show the same file, a blue box around the page of the pane that has the keyboard when
// they do not. It is a window-level overlay because the same-comic box has to cross the
// divider, which a pane cannot draw over.
//
// The overlay is paint only: the pages keep the mouse, the focus and the keys.
class CompareFrameOverlay : public QWidget
{
    Q_OBJECT
public:
    enum class Kind {
        None = 0,
        SameComic = 1,
        ActivePane = 2
    };

    explicit CompareFrameOverlay(QWidget *parent = nullptr);

    // `rect` is in this widget's coordinates. An empty rectangle clears the frame.
    void setFrame(const QRect &rect, Kind kind);
    void clear();

    QRect frameRect() const { return frame; }
    QColor color() const { return frameColor; }
    Kind kind() const { return frameKind; }

    // The pen width, in pixels, of the thin line.
    static int lineWidth();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QRect frame;
    QColor frameColor;
    Kind frameKind = Kind::None;
};

}
}

#endif // YACREADER_COMPARE_FRAME_OVERLAY_H
