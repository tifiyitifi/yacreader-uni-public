#ifndef YACREADER_COMPARE_DUPL_MERGE_PREVIEW_H
#define YACREADER_COMPARE_DUPL_MERGE_PREVIEW_H

#include "dupl_export_settings.h"
#include "dupl_session.h"

#include <QAbstractListModel>
#include <QPair>
#include <QPixmap>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include <functional>

class QComboBox;
class QFontMetrics;
class QListView;
class QToolButton;

namespace YACReader {
namespace Compare {
namespace Dupl {

enum class PreviewColumn {
    Ordinal = 0,
    Thumbnail = 1,
    PageNumber = 2,
    Saved = 3,
    Deleted = 4
};

struct MergePreviewLayout {
    QVector<PreviewColumn> leftColumns;
    QVector<PreviewColumn> rightColumns;
    int thumbnailSize = 56;

    bool operator==(const MergePreviewLayout &other) const
    {
        return leftColumns == other.leftColumns && rightColumns == other.rightColumns && thumbnailSize == other.thumbnailSize;
    }
};

MergePreviewLayout defaultMergePreviewLayout();
QVector<PreviewColumn> defaultPreviewColumns(bool leftPane);
QString previewColumnsToString(const QVector<PreviewColumn> &columns);
QVector<PreviewColumn> previewColumnsFromString(const QString &text, bool leftPane);
// Reads a stored order; the empty text and the old default orders fall back to the current
// defaults, while any custom order is kept exactly.
QVector<PreviewColumn> previewColumnsFromStored(const QString &text, bool leftPane);
QString previewColumnLabel(PreviewColumn column);
// Numeric columns are measured from the view font and the widest value they can show.
int previewOrdinalColumnWidth(const QFontMetrics &metrics, int exportedCount);
int previewPageNumberColumnWidth(const QFontMetrics &metrics, int maxSourcePageNumber);

// The shared, editable model behind the preview in the side panel and in the export dialog.
// It reads the live Session; the marks and the order live there, and the view never keeps a
// second copy. Page numbering is computed from the current export content rule.
class MergePreviewModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Role {
        PageRefRole = Qt::UserRole + 1,
        OrdinalRole,
        SavedRole,
        DeletedRole,
        ExportedRole,
        LeftPaneRole
    };

    explicit MergePreviewModel(QObject *parent = nullptr);

    using PageLoader = std::function<QByteArray(const PageRef &)>;
    void setContext(Session *session, bool leftIsA, ExportContent content, PageLoader loader);
    void refresh();

    void setExportContent(ExportContent content);
    ExportContent exportContent() const { return content; }
    void setLayout(const MergePreviewLayout &layout);
    const MergePreviewLayout &previewLayout() const { return layout; }
    bool reorderEnabled() const { return canReorder; }
    void setReorderEnabled(bool enabled) { canReorder = enabled; }

    const QVector<PageRef> &pages() const { return rows; }
    QVector<PageRef> exportedPages() const;
    PageRef pageAt(int row) const { return row >= 0 && row < rows.size() ? rows.at(row) : PageRef(); }
    bool isLeftPane(const PageRef &page) const;
    int ordinalAt(int row) const { return row >= 0 && row < ordinals.size() ? ordinals.at(row) : -1; }
    int exportedCount() const { return totalOrdinals; }
    QVector<PreviewColumn> columnsFor(bool leftPane) const;
    int pageCount(Book book) const { return session == nullptr ? 0 : session->pageCount(book); }
    Book leftBook() const { return leftIsA ? Book::A : Book::B; }
    Book rightBook() const { return leftIsA ? Book::B : Book::A; }
    int selectedCount(Book book, ExportContent rule) const;
    int notDeletedCount(Book book) const;
    int maxSourcePageNumber() const { return qMax(pageCount(Book::A), pageCount(Book::B)); }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QStringList mimeTypes() const override;
    QMimeData *mimeData(const QModelIndexList &indexes) const override;
    Qt::DropActions supportedDragActions() const override;
    Qt::DropActions supportedDropActions() const override;

signals:
    void exportContentChanged(ExportContent content);
    void previewLayoutChanged();

private:
    void rebuildOrdinals();
    void clearThumbnails();
    QPixmap thumbnailFor(const PageRef &page) const;

    Session *session = nullptr;
    bool leftIsA = true;
    ExportContent content = ExportContent::NotDeleted;
    PageLoader pageLoader;
    QVector<PageRef> rows;
    QVector<int> ordinals;
    int totalOrdinals = 0;
    MergePreviewLayout layout;
    bool canReorder = true;
    QString cachedBookA;
    QString cachedBookB;
    int cachedPageCountA = -1;
    int cachedPageCountB = -1;
    mutable QHash<PageRef, QPixmap> thumbnailCache;
};

// The fixed 28 px row controls stay at the two edges of the row whatever the list width;
// the cells fit between them, with the thumbnail column shrinking first when the room is thin.
struct PreviewRowGeometry {
    QRect handle;
    QRect more;
    QRect content;
    QVector<QPair<PreviewColumn, QRect>> cells;
};
PreviewRowGeometry previewRowGeometry(const MergePreviewModel &model, int row, const QRect &rowRect,
                                      const QFontMetrics &metrics);

// One reusable preview widget: the content filter, the settings button, the default-order
// button and the reorderable list. It reports edits; the window applies them through the
// compare undo stack and refreshes the shared model.
class MergePreviewView : public QWidget
{
    Q_OBJECT
public:
    explicit MergePreviewView(QWidget *parent = nullptr);

    void setModel(MergePreviewModel *model);
    MergePreviewModel *model() const { return previewModel; }
    void setOrderEditingEnabled(bool enabled);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void markToggleRequested(const YACReader::Compare::Dupl::PageRef &page, bool keep);
    void moveRequested(int fromRow, int targetRow);
    void resetOrderRequested();
    void pageChosen(const YACReader::Compare::Dupl::PageRef &page);
    void exportContentChanged(YACReader::Compare::Dupl::ExportContent content);

private:
    void openLayoutSettings();
    void syncContentCombo();
    void updateEmptyState();

    MergePreviewModel *previewModel = nullptr;
    QComboBox *contentCombo = nullptr;
    QToolButton *settingsButton = nullptr;
    QToolButton *resetButton = nullptr;
    QListView *list = nullptr;
    bool syncingCombo = false;
    bool orderEditingEnabled = true;
};

} // namespace Dupl
} // namespace Compare
} // namespace YACReader

#endif // YACREADER_COMPARE_DUPL_MERGE_PREVIEW_H
