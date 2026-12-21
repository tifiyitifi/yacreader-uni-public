#ifndef YACREADER_PANELS_TOOL_PANEL_H
#define YACREADER_PANELS_TOOL_PANEL_H

#include "floating_panel.h"
#include "themable.h"

#include <QColor>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

class QFrame;
class QLabel;
class QPaintEvent;
class QScrollArea;
class QToolButton;
class QVBoxLayout;

namespace YACReader {
namespace Panels {

class PanelDragHandle;
class ToolDragController;
class ToolSection;

// The one window a reader's tools live in: a stack of sections over the page.
//
// It is a FloatingPanel, so it is dragged, clamped, resized and remembered like
// any other, and it adds the part that makes several tools one surface: the
// sections, their order, which of them are on, and the status line that stays
// put while the sections scroll.
//
// A section header is a drag source. The panel moves the section itself instead
// of starting a Qt drag, so the same steps an offscreen test walks are the ones
// the pointer walks: `beginSectionDrag`, `updateSectionDrag`, `finishSectionDrag`.
class ToolPanel : public FloatingPanel, protected Themable
{
    Q_OBJECT
public:
    explicit ToolPanel(QWidget *parent = nullptr);
    ~ToolPanel() override;

    // The key the order of the sections is stored under.
    void setHostId(const QString &id);
    QString hostId() const;

    // The word on the window's own title bar. Empty hides it.
    void setTitle(const QString &title);
    QString title() const;

    // The line pinned above the sections: the state of the book, a progress.
    // The panel takes ownership of `widget`; null removes the current one. It
    // sits under the title bar and outside the scrolled sections, so a short
    // window keeps it on screen.
    void setStatusWidget(QWidget *widget);
    QWidget *statusWidget() const;
    // The strip is the task's own: the webtoon tools keep the measurement in it,
    // a page manga has nothing to say there. A hidden strip keeps its widget.
    void setStatusVisible(bool visible);

    // The widget the tools themselves live in: one surface above the sections,
    // outside the fold and outside the scroll. A window whose tools are a flat
    // set of rows holds them here, so no group has to be opened to reach them.
    // The panel takes ownership; null removes it.
    void setContent(QWidget *widget);
    QWidget *contentWidget() const;

    // The pane has one tool at a time: the converted webtoon's tools, or the
    // cross-page tools of a page manga. The block is the second surface the
    // window can show, kept beside the content above and never shown with it.
    // The panel takes ownership; null removes it.
    void setBlockContent(QWidget *widget);
    QWidget *blockContent() const;
    void setBlockVisible(bool visible);
    bool isBlockVisible() const;

    // The size a window stored belongs to the content it held. When the content
    // changes shape, the old size is dropped once so the window opens at the size
    // its new content needs, not at the height of the one it replaced. Returns
    // true when a stored size was dropped.
    bool applyContentRevision(int revision);
    // Grows the window, never shrinks it, when a row of its content appears (a
    // join on this page, an undo step, a selected line): the surface must stay
    // whole without a scrollbar. A size the reader chose is kept if it is already
    // tall enough.
    void ensureContentFits();
    // The other direction: a group the reader folds gives its room back. Only
    // used when a group closes, so a size chosen by hand is kept while the
    // groups are open. `releasedHeight` is the body that just went away, for the
    // case the layout has not recomputed its hint yet.
    void shrinkToContent(int releasedHeight = 0);

    // The title bar is what moves the window; the sections are dragged by their
    // own titles, which is what this controller turns into a reorder.
    PanelDragHandle *windowHandle() const;
    ToolDragController *dragController() const;
    QToolButton *closeButton() const;

    // A window may keep one section behind a gear: the settings of the tools it
    // holds, which the reader opens on purpose and not by default. An empty id
    // hides the gear.
    void setSettingsSection(const QString &id);
    QString settingsSection() const;
    QToolButton *settingsButton() const;

    void addSection(ToolSection *section);
    void insertSection(ToolSection *section, int index);
    // Detaches `section` from the window without deleting it: a section that is
    // torn off lives in a window of its own.
    void removeSection(ToolSection *section);
    QList<ToolSection *> sections() const;
    ToolSection *section(const QString &id) const;
    int sectionCount() const;

    void setSectionVisible(const QString &id, bool visible);
    bool isSectionVisible(const QString &id) const;

    QStringList sectionOrder() const;
    void applySectionOrder(const QStringList &ids);
    // Reads the order the reader left, and writes the current one.
    void restoreSectionOrder();
    void storeSectionOrder();

    // Gives the default layout back: every section that was torn off returns,
    // the default order is restored, the folds open and the window sits at its
    // default place and size.
    void resetLayout();

    // A window the reader tore a section into is still a ToolPanel, so it can
    // be dragged, clamped and remembered like any other, and it can join its
    // section back into a window as easily as it was pulled out.
    void setTearOffEnabled(bool enabled);
    bool isTearOffEnabled() const;
    bool isSectionWindow() const;
    void setSectionWindow(bool sectionWindow);

    // The drag step with the pointer's place: a release outside the window
    // tears the section off, or joins the window under the pointer.
    void updateSectionDragAt(const QPoint &globalPosition);

    // The sibling window under a global point, never this one.
    ToolPanel *toolWindowAt(const QPoint &globalPosition) const;

    // Removes `section` without deleting it. The caller owns it until it is
    // added to a window again.
    ToolSection *takeSection(ToolSection *section);

    // Moves `section` into this window at `index` (-1 appends), taking it from
    // whichever window held it.
    bool adoptSection(ToolSection *section, int index = -1);

    // Pulls `section` out into a window of its own under the pointer. A window
    // with one section is still a window: it is dragged by its own title bar.
    ToolPanel *tearOffSection(ToolSection *section, const QPoint &globalPosition);

    // Rebuilds the windows a previous opening had torn sections into. The
    // caller decides whether to show them.
    void restoreDetachedSections();

    // The section under a point of the panel, and the place a dragged section
    // would land: `index` is the place among the *other* sections, 0 to count.
    ToolSection *sectionAt(const QPoint &positionInPanel) const;
    int insertionIndexAt(const QPoint &positionInPanel) const;

    void beginSectionDrag(ToolSection *section);
    void updateSectionDrag(const QPoint &positionInPanel);
    void finishSectionDrag();
    void cancelSectionDrag();
    bool isDraggingSection() const;
    ToolSection *draggedSection() const;
    int dragInsertIndex() const;

    // The window's ground and its two text weights. They come from the reader
    // theme's tool surface, are re-applied when the theme changes, and fall back
    // to the dark glass this window used before when a theme carries no colours.
    QColor groundColor() const;
    QColor textColor() const;
    QColor mutedColor() const;
    QString panelStyleSheet() const;

    QSize naturalSize() const override;

signals:
    void sectionOrderChanged();
    void sectionCloseRequested(ToolSection *section);
    // The place a drop left the section at, or -1 when the drag was cancelled.
    void sectionDragFinished(ToolSection *section, int index);
    // A section left the window for one under the pointer.
    void sectionTornOff(ToolSection *section, ToolPanel *window);
    // A window of its own no longer holds a section: the pane can let it go.
    void windowEmptied(ToolPanel *window);
    // A section was shown or hidden, from the window or from a menu entry.
    void sectionVisibilityChanged(const QString &id, bool visible);

protected:
    void applyTheme(const Theme &theme) override;
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void applyOrder(const QList<ToolSection *> &order);
    void applyDragPosition(const QPoint &positionInPanel);
    // The height the content actually asks for, with no cap: `naturalSize()`
    // is this clamped to what a window may take, while giving height back
    // compares against the whole of it.
    int contentHeight() const;
    void showInsertLine(int index);
    void hideInsertLine();
    void watchSection(ToolSection *section);

    ToolPanel *createSectionWindow(ToolSection *section);
    QString homeOf(const QString &sectionId) const;
    void noteHome(const QString &sectionId);

    QString hostIdValue;
    QWidget *headerBar = nullptr;
    PanelDragHandle *windowDrag = nullptr;
    QLabel *titleLabel = nullptr;
    QToolButton *settingsToolButton = nullptr;
    QToolButton *closeToolButton = nullptr;
    QString settingsId;
    QWidget *flatContent = nullptr;
    QWidget *blockWidget = nullptr;
    bool blockWanted = true;
    QWidget *statusStrip = nullptr;
    ToolDragController *drag = nullptr;
    QWidget *status = nullptr;
    QScrollArea *scroll = nullptr;
    QWidget *sectionsWidget = nullptr;
    QVBoxLayout *sectionsLayout = nullptr;
    QFrame *insertLine = nullptr;

    QList<ToolSection *> sectionList;
    QHash<QString, bool> wanted;
    // The order the sections were first added in: what a reset goes back to.
    QStringList defaultOrder;
    // The window a section belongs to, by section id. A torn-off section still
    // belongs to the window it came from.
    QHash<QString, QString> homeHosts;
    bool tearOffEnabled = true;
    bool sectionWindow = false;
    ToolSection *dragSection = nullptr;
    int dragIndex = -1;
    QPoint dragGlobal;
    bool dragHasGlobal = false;
    bool dragOutside = false;

    QColor groundColorValue { 0, 0, 0, 195 };
    QColor textColorValue { 0xEC, 0xEC, 0xF0 };
    QColor mutedColorValue { 0xB9, 0xB9, 0xC6 };
};

} // namespace Panels
} // namespace YACReader

#endif // YACREADER_PANELS_TOOL_PANEL_H
