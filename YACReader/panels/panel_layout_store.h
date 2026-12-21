#ifndef YACREADER_PANELS_PANEL_LAYOUT_STORE_H
#define YACREADER_PANELS_PANEL_LAYOUT_STORE_H

#include <QPoint>
#include <QPointF>
#include <QSize>
#include <QString>
#include <QStringList>

class QSettings;

namespace YACReader {
namespace Panels {

// Where the reader's floating panels keep their place, their size and the
// sections of their tool window.
//
// Every panel used to write its own key: a fraction of the reader for the
// webtoon panel, a point for the scan panel, a geometry blob for the OCR
// workspace. Nothing could reset them together, and a panel that moved into a
// tool window had to leave its old place behind. One namespace, `panels/`,
// makes "reset the layout" one call and gives a new panel a place to write
// without inventing a key.
//
// An empty id is not stored: a panel that was built on its own, as a test does,
// keeps its defaults instead of writing the reader's settings.
class PanelLayoutStore
{
public:
    // The store over the reader's own settings.
    static PanelLayoutStore &shared();

    // A store over `settings`; null means "the configuration's own settings",
    // read each time, because the configuration is loaded after the static
    // store may have been made. `settings()` never answers a stale pointer.
    explicit PanelLayoutStore(QSettings *settings = nullptr);

    QSettings *settings() const;

    // A place is written in one of two shapes: a share of the reader, which
    // survives a window of another size, or a point, which is what a panel that
    // is placed against the page rather than against the reader keeps.
    bool hasPosition(const QString &id) const;
    QPointF positionFraction(const QString &id) const;
    QPoint positionPoint(const QString &id) const;
    void setPositionFraction(const QString &id, const QPointF &fraction);
    void setPositionPoint(const QString &id, const QPoint &point);
    void clearPosition(const QString &id);

    bool hasSize(const QString &id) const;
    QSize size(const QString &id) const;
    void setSize(const QString &id, const QSize &size);
    void clearSize(const QString &id);

    // A section that is folded to its header stays folded over a reopen.
    bool sectionCollapsed(const QString &id) const;
    void setSectionCollapsed(const QString &id, bool collapsed);

    // The window a section started in. A section torn off is still written
    // back into that window when the layout is reset, whichever window holds it.
    QString sectionHome(const QString &id) const;
    void setSectionHome(const QString &id, const QString &hostId);

    // Whether a section was pulled out into a window of its own, so the next
    // opening can rebuild that window instead of losing the block.
    bool sectionDetached(const QString &id) const;
    void setSectionDetached(const QString &id, bool detached);

    // The order of the sections of one tool window, by section id. Missing ids
    // are the caller's business: it applies the order it knows and appends the
    // rest.
    QStringList hostSections(const QString &id) const;
    void setHostSections(const QString &id, const QStringList &sections);

    // Whether a tool window was on screen. A panel the reader closed does not
    // come back on the next book.
    bool hostVisible(const QString &id) const;
    void setHostVisible(const QString &id, bool visible);

    // Forgets every place, size and fold of every panel.
    void reset();

private:
    QSettings *explicitSettings = nullptr;
    bool followConfiguration = false;
};

} // namespace Panels
} // namespace YACReader

#endif // YACREADER_PANELS_PANEL_LAYOUT_STORE_H
