#ifndef YACREADER_PANELS_TOOL_SECTION_H
#define YACREADER_PANELS_TOOL_SECTION_H

#include <QString>
#include <QWidget>

class QLabel;
class QToolButton;
class QVBoxLayout;
class QPaintEvent;

namespace YACReader {
namespace Panels {

class PanelDragHandle;

// One block of a tool window: a title bar that folds and closes, and the
// controls the block carries.
//
// The title bar is the drag handle, which is why a section can be pulled out of
// its window later without the section knowing how a drag is performed. The
// content keeps its own focus and its own keys: only the bar starts a drag, so
// a button or a field inside a section still takes the click it is given.
class ToolSection : public QWidget
{
    Q_OBJECT
public:
    explicit ToolSection(const QString &id, QWidget *parent = nullptr);
    ~ToolSection() override;

    // Stable across sessions: the fold and the place in the window are stored
    // under it. An empty id is a section nothing is remembered about.
    QString id() const;

    void setTitle(const QString &title);
    QString title() const;

    // The section takes ownership of `content` and replaces what it held.
    void setContent(QWidget *content);
    QWidget *content() const;

    // A short line beside the title: a count, a state, a progress word. An
    // empty string hides it rather than leaving an empty gap.
    void setStatusText(const QString &text);
    QString statusText() const;

    void setCollapsible(bool collapsible);
    bool isCollapsible() const;

    void setClosable(bool closable);
    bool isClosable() const;

    bool isCollapsed() const;
    void setCollapsed(bool collapsed);
    void toggleCollapsed();

    QWidget *header() const;
    PanelDragHandle *dragHandle() const;
    QToolButton *collapseButton() const;
    QToolButton *closeButton() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void collapsedChanged(bool collapsed);
    void closeRequested();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void updateCollapseButton();

    QString sectionId;
    QWidget *headerWidget = nullptr;
    PanelDragHandle *handle = nullptr;
    QLabel *titleLabel = nullptr;
    QLabel *statusLabel = nullptr;
    QToolButton *collapse = nullptr;
    QToolButton *close = nullptr;
    QWidget *body = nullptr;
    QVBoxLayout *layout = nullptr;
    bool collapsed = false;
    bool collapsible = true;
    bool closable = false;
};

} // namespace Panels
} // namespace YACReader

#endif // YACREADER_PANELS_TOOL_SECTION_H
