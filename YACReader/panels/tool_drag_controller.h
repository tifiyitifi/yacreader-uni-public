#ifndef YACREADER_PANELS_TOOL_DRAG_CONTROLLER_H
#define YACREADER_PANELS_TOOL_DRAG_CONTROLLER_H

#include <QObject>
#include <QPoint>

class QEvent;

namespace YACReader {
namespace Panels {

class ToolPanel;
class ToolSection;

// Turns a pointer drag on a section title into the steps a tool window
// understands: press, the moves that cross the threshold, release at a place.
//
// The steps are explicit so the whole gesture can be walked without a real
// pointer, which is what the offscreen suite does. The window moves the section
// itself; this class only decides when a press became a drag and where it ended.
class ToolDragController : public QObject
{
    Q_OBJECT
public:
    explicit ToolDragController(ToolPanel *panel, QObject *parent = nullptr);

    void setPanel(ToolPanel *panel);
    ToolPanel *panel() const;

    // Makes the title bar of `section` a drag source, and its double click a
    // fold. Watching the same section twice is harmless.
    void watch(ToolSection *section);
    void unwatch(ToolSection *section);

    void press(ToolSection *section, const QPoint &globalPosition);
    void move(const QPoint &globalPosition);
    void release(const QPoint &globalPosition);
    void cancel();

    bool isPressed() const;
    bool isDragging() const;
    ToolSection *pressedSection() const;

protected:
    // While a gesture is in progress the controller listens to the whole
    // application: Escape abandons the drag even when the keyboard belongs to
    // the reader and not to the window being dragged.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void reset();

    ToolPanel *host = nullptr;
    ToolSection *section = nullptr;
    QPoint pressGlobal;
    bool pressed = false;
    bool dragging = false;
    bool listening = false;
};

} // namespace Panels
} // namespace YACReader

#endif // YACREADER_PANELS_TOOL_DRAG_CONTROLLER_H
