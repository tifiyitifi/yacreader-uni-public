#include "dupl_merge_preview.h"

#include "dupl_export.h"
#include "dupl_merge.h"

#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEnterEvent>
#include <QFontMetrics>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QHelpEvent>
#include <QImageReader>
#include <QItemSelectionModel>
#include <QLabel>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

const char *kPreviewRowMime = "application/x-yacreader-dupl-preview-row";

constexpr int kPreviewActionSize = 28;
constexpr int kPreviewEdgeInset = 4;
constexpr int kPreviewColumnSpacing = 4;
constexpr int kPreviewMinOrdinalWidth = 28;
constexpr int kPreviewMinPageNumberWidth = 34;
constexpr int kPreviewColumnPadding = 12;
constexpr int kPreviewMinThumbnailWidth = 24;
constexpr int kPreviewTightColumnPadding = 4;

enum class PreviewIcon {
    ResetOrder,
    Settings,
    Grip,
    More
};

enum class RowControl {
    None,
    Handle,
    Saved,
    Deleted,
    More
};

bool isLeftToken(PreviewColumn column)
{
    return column == PreviewColumn::Ordinal || column == PreviewColumn::PageNumber;
}

int previewDigits(int total)
{
    int width = 0;
    for (int count = qMax(1, total); count > 0; count /= 10)
        ++width;
    return qMax(2, width);
}

QColor blendColor(const QColor &base, const QColor &overlay, qreal amount)
{
    const qreal t = qBound(0.0, amount, 1.0);
    return QColor::fromRgbF(base.redF() + (overlay.redF() - base.redF()) * t,
                            base.greenF() + (overlay.greenF() - base.greenF()) * t,
                            base.blueF() + (overlay.blueF() - base.blueF()) * t,
                            base.alphaF());
}

QColor withAlpha(QColor color, int alpha)
{
    color.setAlpha(qBound(0, alpha, 255));
    return color;
}

// One quiet surface for every icon-only action in the preview: a faint rounded tile at rest,
// a highlight tint on hover, a deeper tint while pressed and a clearly reduced disabled state.
void paintGhostSurface(QPainter *painter, const QRect &rect, const QPalette &palette,
                       bool enabled, bool hovered, bool pressed)
{
    const QColor highlight = palette.color(QPalette::Highlight);
    QColor fill = palette.color(QPalette::Button);
    QColor border = palette.color(QPalette::Mid);
    if (!enabled) {
        fill = withAlpha(fill, 55);
        border = withAlpha(border, 45);
    } else if (pressed) {
        fill = withAlpha(highlight, 85);
        border = withAlpha(highlight, 210);
    } else if (hovered) {
        fill = withAlpha(highlight, 42);
        border = withAlpha(highlight, 165);
    } else {
        fill = withAlpha(fill, 115);
        border = withAlpha(border, 85);
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setPen(QPen(border, 1.0));
    painter->setBrush(fill);
    painter->drawRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), 6.0, 6.0);
    painter->restore();
}

void paintPreviewIcon(QPainter *painter, const QRect &rect, PreviewIcon icon, const QColor &color)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    const QPointF center = QRectF(rect).center();
    const QPen pen(color, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);

    switch (icon) {
    case PreviewIcon::ResetOrder: {
        const qreal radius = 5.7;
        const QRectF arcRect(center.x() - radius, center.y() - radius, radius * 2.0, radius * 2.0);
        const qreal start = 55.0;
        const qreal sweep = 275.0;
        QPainterPath path;
        path.arcMoveTo(arcRect, start);
        path.arcTo(arcRect, start, sweep);
        painter->drawPath(path);

        const qreal radians = qDegreesToRadians(start + sweep);
        const QPointF tip(center.x() + radius * qCos(radians), center.y() - radius * qSin(radians));
        const QPointF tangent(-qSin(radians), -qCos(radians));
        const QPointF normal(-tangent.y(), tangent.x());
        const QPointF back = tip - tangent * 3.0;
        painter->drawLine(tip, back + normal * 2.2);
        painter->drawLine(tip, back - normal * 2.2);
        break;
    }
    case PreviewIcon::Settings: {
        const qreal knobOffsets[3] = { 2.3, -2.4, 1.5 };
        for (int index = 0; index < 3; ++index) {
            const qreal y = center.y() + (index - 1) * 4.2;
            const qreal knob = center.x() + knobOffsets[index];
            painter->drawLine(QPointF(center.x() - 6.2, y), QPointF(knob - 2.5, y));
            painter->drawLine(QPointF(knob + 2.5, y), QPointF(center.x() + 6.2, y));
        }
        painter->save();
        painter->setPen(Qt::NoPen);
        painter->setBrush(color);
        for (int index = 0; index < 3; ++index) {
            const qreal y = center.y() + (index - 1) * 4.2;
            painter->drawEllipse(QPointF(center.x() + knobOffsets[index], y), 1.8, 1.8);
        }
        painter->restore();
        break;
    }
    case PreviewIcon::Grip: {
        painter->setPen(Qt::NoPen);
        painter->setBrush(color);
        for (int column = -1; column <= 1; column += 2) {
            for (int row = -1; row <= 1; ++row) {
                const QPointF dot(center.x() + column * 2.2, center.y() + row * 4.2);
                painter->drawEllipse(dot, 1.3, 1.3);
            }
        }
        break;
    }
    case PreviewIcon::More: {
        painter->setPen(Qt::NoPen);
        painter->setBrush(color);
        for (int index = -1; index <= 1; ++index) {
            const QPointF dot(center.x() + index * 4.8, center.y());
            painter->drawEllipse(dot, 1.45, 1.45);
        }
        break;
    }
    }

    painter->restore();
}

QColor ghostIconColor(const QPalette &palette, bool enabled, bool hovered, bool pressed)
{
    QColor color = palette.color(QPalette::Text);
    if (!enabled)
        color.setAlpha(75);
    else if (hovered || pressed)
        color.setAlpha(240);
    else
        color.setAlpha(180);
    return color;
}

void paintGhostIconButton(QPainter *painter, const QRect &rect, const QPalette &palette,
                          PreviewIcon icon, bool enabled, bool hovered, bool pressed)
{
    paintGhostSurface(painter, rect, palette, enabled, hovered, pressed);
    paintPreviewIcon(painter, rect, icon, ghostIconColor(palette, enabled, hovered, pressed));
}

class PreviewIconButton : public QToolButton
{
public:
    explicit PreviewIconButton(PreviewIcon icon, QWidget *parent = nullptr)
        : QToolButton(parent), icon(icon)
    {
        setFixedSize(kPreviewActionSize, kPreviewActionSize);
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
    }

    QSize sizeHint() const override { return QSize(kPreviewActionSize, kPreviewActionSize); }

protected:
    void enterEvent(QEnterEvent *event) override
    {
        hovered = true;
        update();
        QToolButton::enterEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        hovered = false;
        update();
        QToolButton::leaveEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        const bool active = isEnabled();
        const bool hot = active && (hovered || underMouse());
        paintGhostIconButton(&painter, rect(), palette(), icon, active, hot, active && isDown());
    }

private:
    PreviewIcon icon;
    bool hovered = false;
};

// The two mark controls are unmistakably different shapes: a check badge for keep and a cross
// badge for delete. A lit mark is saturated and glowing; an unmarked control is a dim neutral
// outline that strengthens on hover. The page row may be faded for an excluded page, but its
// mark cells keep full strength so a marked delete never reads as merely unmarked.
void paintMarkToggle(QPainter *painter, const QRect &cellRect, bool keep, bool on,
                     const QPalette &palette, bool hovered)
{
    const QPoint center = cellRect.center();
    const QRectF badge(center.x() - 10.0, center.y() - 10.0, 20.0, 20.0);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const auto drawGlyph = [painter, center, keep](const QColor &color, qreal width) {
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (keep) {
            QPainterPath check;
            check.moveTo(center.x() - 4.5, center.y() + 0.5);
            check.lineTo(center.x() - 1.2, center.y() + 3.8);
            check.lineTo(center.x() + 5.0, center.y() - 3.6);
            painter->drawPath(check);
        } else {
            painter->drawLine(QPointF(center.x() - 4.0, center.y() - 4.0),
                              QPointF(center.x() + 4.0, center.y() + 4.0));
            painter->drawLine(QPointF(center.x() + 4.0, center.y() - 4.0),
                              QPointF(center.x() - 4.0, center.y() + 4.0));
        }
    };

    if (hovered) {
        const QColor halo = withAlpha(palette.color(QPalette::Highlight), on ? 42 : 50);
        painter->setPen(Qt::NoPen);
        painter->setBrush(halo);
        painter->drawEllipse(badge.adjusted(-4.0, -4.0, 4.0, 4.0));
    }

    if (on) {
        const QColor color = keep ? QColor(46, 158, 99) : QColor(205, 63, 63);
        QColor glow = color;
        glow.setAlpha(hovered ? 82 : 58);
        painter->setPen(Qt::NoPen);
        painter->setBrush(glow);
        painter->drawEllipse(badge.adjusted(-2.5, -2.5, 2.5, 2.5));
        painter->setPen(QPen(color.darker(125), 1.2));
        painter->setBrush(color);
        painter->drawEllipse(badge);
        drawGlyph(Qt::white, 2.2);
    } else {
        const QColor base = palette.color(QPalette::Text);
        painter->setPen(QPen(withAlpha(base, hovered ? 215 : 170), 1.2));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(badge);
        drawGlyph(withAlpha(base, hovered ? 175 : 140), 1.8);
    }

    painter->restore();
}

int columnWidth(PreviewColumn column, int thumbnailWidth, const MergePreviewModel &model,
                const QFontMetrics &metrics)
{
    switch (column) {
    case PreviewColumn::Ordinal:
        return previewOrdinalColumnWidth(metrics, model.exportedCount());
    case PreviewColumn::Thumbnail:
        return thumbnailWidth;
    case PreviewColumn::PageNumber:
        return previewPageNumberColumnWidth(metrics, model.maxSourcePageNumber());
    case PreviewColumn::Saved:
    case PreviewColumn::Deleted:
        return 28;
    }
    return 28;
}

// In a tight row the numeric padding gives way before a page number is clipped; the text
// itself never shrinks, so the columns still follow the font and the widest number they hold.
int columnCompactWidth(PreviewColumn column, const MergePreviewModel &model, const QFontMetrics &metrics)
{
    switch (column) {
    case PreviewColumn::Ordinal: {
        const QString sample(previewDigits(model.exportedCount()), QLatin1Char('0'));
        return qMax(kPreviewMinOrdinalWidth - kPreviewTightColumnPadding,
                    metrics.horizontalAdvance(sample) + kPreviewTightColumnPadding);
    }
    case PreviewColumn::PageNumber: {
        const QString sample = QString::number(qMax(1, model.maxSourcePageNumber()));
        return qMax(kPreviewMinPageNumberWidth - kPreviewTightColumnPadding,
                    metrics.horizontalAdvance(sample) + kPreviewTightColumnPadding);
    }
    case PreviewColumn::Thumbnail:
        return 0;
    case PreviewColumn::Saved:
    case PreviewColumn::Deleted:
        return 28;
    }
    return 28;
}

class PreviewDelegate : public QStyledItemDelegate
{
public:
    explicit PreviewDelegate(MergePreviewModel *model, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), model(model)
    {
    }

    void setOrderEditingEnabled(bool enabled) { orderEditingEnabled = enabled; }

    void setHover(int row, RowControl control)
    {
        hoverRow = row;
        hoverControl = control;
    }

    void setPressed(int row, RowControl control)
    {
        pressedRow = row;
        pressedControl = control;
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        Q_UNUSED(option);
        Q_UNUSED(index);
        // The row takes whatever width the viewport gives it; the cells adapt in paint and
        // hit geometry instead of forcing a horizontal scrollbar that hides the row menu.
        return QSize(1, qMax(42, model->previewLayout().thumbnailSize + 10));
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        const QRect rect = option.rect;
        const QPalette &palette = option.palette;
        const int row = index.row();
        const bool selected = option.state & QStyle::State_Selected;
        const bool rowHovered = row == hoverRow;

        QColor background = row % 2 == 1 ? palette.alternateBase().color() : palette.base().color();
        if (selected)
            background = blendColor(background, palette.highlight().color(), 0.20);
        else if (rowHovered)
            background = blendColor(background, palette.highlight().color(), 0.07);
        painter->fillRect(rect, background);
        painter->setPen(QPen(withAlpha(palette.mid().color(), 130), 1.0));
        painter->drawLine(rect.left(), rect.bottom(), rect.right(), rect.bottom());

        const bool exported = model->data(index, MergePreviewModel::ExportedRole).toBool();
        const PreviewRowGeometry geometry = previewRowGeometry(*model, row, rect, option.fontMetrics);
        const QColor textColor = palette.color(QPalette::Text);

        const auto paintRowAction = [&](const QRect &buttonRect, PreviewIcon icon, RowControl control) {
            const bool hovered = orderEditingEnabled && rowHovered && hoverControl == control;
            const bool pressed = orderEditingEnabled && row == pressedRow && pressedControl == control;
            painter->save();
            if (!orderEditingEnabled)
                painter->setOpacity(0.55);
            else if (!exported && !hovered)
                painter->setOpacity(0.72);
            paintGhostIconButton(painter, buttonRect, palette, icon, orderEditingEnabled, hovered, pressed);
            painter->restore();
        };
        paintRowAction(geometry.handle, PreviewIcon::Grip, RowControl::Handle);
        paintRowAction(geometry.more, PreviewIcon::More, RowControl::More);

        painter->save();
        painter->setClipRect(geometry.content);
        for (const auto &cell : geometry.cells) {
            const QRect cellRect = cell.second;
            if (!cellRect.intersects(geometry.content))
                continue;
            switch (cell.first) {
            case PreviewColumn::Ordinal: {
                const int ordinal = model->ordinalAt(row);
                const QString text = ordinal > 0
                        ? QStringLiteral("%1").arg(ordinal, previewDigits(model->exportedCount()), 10, QChar('0'))
                        : QStringLiteral("\u2013");
                painter->setPen(textColor);
                painter->drawText(cellRect, Qt::AlignCenter, text);
                break;
            }
            case PreviewColumn::PageNumber: {
                painter->setPen(textColor);
                painter->drawText(cellRect, Qt::AlignCenter, QString::number(model->pageAt(row).page + 1));
                break;
            }
            case PreviewColumn::Thumbnail: {
                if (cellRect.width() <= 4 || cellRect.height() <= 4)
                    break;
                painter->save();
                if (!exported)
                    painter->setOpacity(0.42);
                painter->setPen(QPen(palette.mid().color(), 1.0));
                painter->setBrush(Qt::NoBrush);
                painter->drawRect(cellRect);
                const QPixmap thumb = model->data(index, Qt::DecorationRole).value<QPixmap>();
                if (!thumb.isNull()) {
                    const QSize shown = thumb.size().scaled(cellRect.size() - QSize(4, 4), Qt::KeepAspectRatio);
                    const QRect target(cellRect.center().x() - shown.width() / 2,
                                       cellRect.center().y() - shown.height() / 2,
                                       shown.width(), shown.height());
                    painter->drawPixmap(target, thumb);
                }
                painter->restore();
                break;
            }
            case PreviewColumn::Saved:
            case PreviewColumn::Deleted: {
                const bool keep = cell.first == PreviewColumn::Saved;
                const bool on = keep ? model->data(index, MergePreviewModel::SavedRole).toBool()
                                     : model->data(index, MergePreviewModel::DeletedRole).toBool();
                const RowControl control = keep ? RowControl::Saved : RowControl::Deleted;
                const bool hovered = rowHovered && hoverControl == control;
                paintMarkToggle(painter, cellRect, keep, on, palette, hovered);
                break;
            }
            }
        }
        painter->restore();
        painter->restore();
    }

private:
    MergePreviewModel *model = nullptr;
    bool orderEditingEnabled = true;
    int hoverRow = -1;
    RowControl hoverControl = RowControl::None;
    int pressedRow = -1;
    RowControl pressedControl = RowControl::None;
};

class PreviewListView : public QListView
{
    Q_OBJECT
public:
    explicit PreviewListView(QWidget *parent = nullptr)
        : QListView(parent)
    {
        setObjectName(QStringLiteral("duplMergePreviewList"));
        setSelectionBehavior(QAbstractItemView::SelectRows);
        setSelectionMode(QAbstractItemView::SingleSelection);
        setEditTriggers(QAbstractItemView::NoEditTriggers);
        setFocusPolicy(Qt::NoFocus);
        setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setMouseTracking(true);
        setDropIndicatorShown(false);
        setDragDropMode(QAbstractItemView::DragDrop);
        setDefaultDropAction(Qt::MoveAction);
        setDragEnabled(true);
        setAcceptDrops(true);
        viewport()->setAcceptDrops(true);
    }

    void setPreviewModel(MergePreviewModel *value)
    {
        previewModel = value;
        cachedDelegate = new PreviewDelegate(value, this);
        cachedDelegate->setOrderEditingEnabled(orderEditingEnabled);
        setModel(value);
        setItemDelegate(cachedDelegate);
    }

    void setOrderEditingEnabled(bool enabled)
    {
        orderEditingEnabled = enabled;
        setDragEnabled(enabled);
        setAcceptDrops(enabled);
        viewport()->setAcceptDrops(enabled);
        if (cachedDelegate != nullptr) {
            cachedDelegate->setOrderEditingEnabled(enabled);
            cachedDelegate->setHover(-1, RowControl::None);
            cachedDelegate->setPressed(-1, RowControl::None);
        }
        hoverRow = -1;
        hoverControl = RowControl::None;
        pressedRow = -1;
        pressedControl = RowControl::None;
        dragArmed = false;
        pageClickArmed = false;
        pageClickRow = -1;
        clearDropTarget();
        viewport()->unsetCursor();
        viewport()->update();
    }

    void selectRow(int row)
    {
        if (previewModel == nullptr || row < 0 || row >= previewModel->rowCount())
            return;
        const QModelIndex index = previewModel->index(row);
        selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }

signals:
    void markToggleRequested(const YACReader::Compare::Dupl::PageRef &page, bool keep);
    void moveRequested(int fromRow, int targetRow);
    void moreRequested(int row, const QPoint &globalPos);
    void pageChosen(const YACReader::Compare::Dupl::PageRef &page);

protected:
    bool viewportEvent(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            auto *help = static_cast<QHelpEvent *>(event);
            const RowHit hit = hitAt(help->pos());
            if (hit.index.isValid()) {
                if (hit.control == RowControl::Saved || hit.control == RowControl::Deleted) {
                    const bool keep = hit.control == RowControl::Saved;
                    const bool on = keep ? previewModel->data(hit.index, MergePreviewModel::SavedRole).toBool()
                                         : previewModel->data(hit.index, MergePreviewModel::DeletedRole).toBool();
                    const QString text = keep
                            ? (on ? MergePreviewView::tr("Clear the keep mark")
                                  : MergePreviewView::tr("Mark this page to keep"))
                            : (on ? MergePreviewView::tr("Clear the delete mark")
                                  : MergePreviewView::tr("Mark this page for deletion"));
                    QToolTip::showText(help->globalPos(), text, this);
                    return true;
                }
                if (hit.control == RowControl::Handle || hit.control == RowControl::More) {
                    const QString text = orderEditingEnabled
                            ? (hit.control == RowControl::Handle ? MergePreviewView::tr("Drag to reorder")
                                                                 : MergePreviewView::tr("Move row"))
                            : MergePreviewView::tr("Order is fixed in separate export");
                    QToolTip::showText(help->globalPos(), text, this);
                    return true;
                }
            }
            QToolTip::hideText();
        }
        return QListView::viewportEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const RowHit hit = hitAt(event->pos());
        const int row = hit.index.isValid() ? hit.index.row() : -1;
        const RowControl control = hit.control;
        if (row != hoverRow || control != hoverControl) {
            hoverRow = row;
            hoverControl = control;
            if (cachedDelegate != nullptr)
                cachedDelegate->setHover(hoverRow, hoverControl);
            viewport()->update();
        }
        const bool orderControl = control == RowControl::Handle || control == RowControl::More;
        if (control == RowControl::Saved || control == RowControl::Deleted || (orderControl && orderEditingEnabled)) {
            viewport()->setCursor(Qt::PointingHandCursor);
        } else if (dragArmed && (event->buttons() & Qt::LeftButton)) {
            viewport()->setCursor(Qt::ClosedHandCursor);
        } else {
            viewport()->unsetCursor();
        }
        QListView::mouseMoveEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        if (hoverRow != -1 || hoverControl != RowControl::None || pressedRow != -1) {
            hoverRow = -1;
            hoverControl = RowControl::None;
            pressedRow = -1;
            pressedControl = RowControl::None;
            if (cachedDelegate != nullptr) {
                cachedDelegate->setHover(-1, RowControl::None);
                cachedDelegate->setPressed(-1, RowControl::None);
            }
            viewport()->update();
        }
        viewport()->unsetCursor();
        QListView::leaveEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        dragArmed = false;
        pageClickArmed = false;
        pageClickRow = -1;
        const RowHit hit = hitAt(event->pos());
        if (hit.index.isValid() && event->button() == Qt::LeftButton) {
            if (hit.control == RowControl::Handle) {
                dragArmed = orderEditingEnabled;
                if (orderEditingEnabled)
                    setPressed(hit.index.row(), RowControl::Handle);
                QListView::mousePressEvent(event);
                return;
            }
            if (hit.control == RowControl::Saved || hit.control == RowControl::Deleted) {
                setPressed(hit.index.row(), hit.control);
                emit markToggleRequested(previewModel->pageAt(hit.index.row()), hit.control == RowControl::Saved);
                event->accept();
                return;
            }
            if (hit.control == RowControl::More) {
                if (orderEditingEnabled)
                    setPressed(hit.index.row(), RowControl::More);
                event->accept();
                return;
            }
            // The rest of the row selects on press, can drag once the pointer moves, and shows
            // the page on a plain click released on the same row.
            QListView::mousePressEvent(event);
            dragArmed = orderEditingEnabled;
            pageClickArmed = true;
            pageClickRow = hit.index.row();
            return;
        }
        QListView::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const bool left = event->button() == Qt::LeftButton;
        const int moreRow = (left && pressedRow >= 0 && pressedControl == RowControl::More) ? pressedRow : -1;
        const bool pageClick = left && pageClickArmed;
        const int clickedRow = pageClickRow;
        pageClickArmed = false;
        pageClickRow = -1;
        dragArmed = false;
        const RowHit hit = hitAt(event->pos());
        if (moreRow >= 0) {
            clearPressed();
            event->accept();
            if (orderEditingEnabled && previewModel != nullptr && hit.index.isValid() && hit.index.row() == moreRow && hit.control == RowControl::More) {
                const PreviewRowGeometry geometry = previewRowGeometry(
                        *previewModel, moreRow, visualRect(previewModel->index(moreRow)), fontMetrics());
                const QPoint anchor = viewport()->mapToGlobal(QPoint(geometry.more.left(), geometry.more.bottom() + 2));
                emit moreRequested(moreRow, anchor);
            }
            return;
        }
        clearPressed();
        QListView::mouseReleaseEvent(event);
        if (pageClick && previewModel != nullptr && clickedRow >= 0 && clickedRow < previewModel->rowCount() && hit.index.isValid() && hit.index.row() == clickedRow && hit.control == RowControl::None) {
            emit pageChosen(previewModel->pageAt(clickedRow));
        }
    }

    void startDrag(Qt::DropActions supportedActions) override
    {
        clearPressed();
        if (!dragArmed)
            return;
        dragArmed = false;
        pageClickArmed = false;
        pageClickRow = -1;
        clearDropTarget();
        QListView::startDrag(supportedActions);
        stopAutoScroll();
        setState(NoState);
        clearDropTarget();
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        int from = -1;
        if (!orderEditingEnabled || !dragFrom(event->mimeData(), &from)) {
            event->ignore();
            return;
        }
        QListView::dragEnterEvent(event);
        setState(DraggingState);
        event->setDropAction(Qt::MoveAction);
        event->accept();
        updateDropTarget(event->position().toPoint(), from);
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        int from = -1;
        if (!orderEditingEnabled || !dragFrom(event->mimeData(), &from)) {
            event->ignore();
            clearDropTarget();
            return;
        }
        // Let the base class update its dragged position for the auto-scroll near the edges;
        // the insertion line and the accepted action are ours.
        QListView::dragMoveEvent(event);
        event->setDropAction(Qt::MoveAction);
        event->accept();
        updateDropTarget(event->position().toPoint(), from);
    }

    void dragLeaveEvent(QDragLeaveEvent *event) override
    {
        QListView::dragLeaveEvent(event);
        clearDropTarget();
    }

    void dropEvent(QDropEvent *event) override
    {
        int from = -1;
        if (!orderEditingEnabled || !dragFrom(event->mimeData(), &from)) {
            event->ignore();
            clearDropTarget();
            return;
        }
        const int count = previewModel->rowCount();
        const int insertion = insertionAt(event->position().toPoint().y());
        int target = insertion > from ? insertion - 1 : insertion;
        target = qBound(0, target, qMax(0, count - 1));
        event->setDropAction(Qt::MoveAction);
        event->accept();
        stopAutoScroll();
        setState(NoState);
        clearDropTarget();
        if (target != from) {
            // The window reorders the session and refreshes the shared model; wait until the
            // drag loop has finished before that refresh reaches the view.
            QTimer::singleShot(0, this, [this, from, target] { emit moveRequested(from, target); });
        }
    }

    void paintEvent(QPaintEvent *event) override
    {
        QListView::paintEvent(event);
        if (dropInsertion < 0 || dropTarget < 0 || dropTarget == dropFrom || previewModel == nullptr)
            return;
        const int count = previewModel->rowCount();
        if (count <= 0)
            return;
        int y = 0;
        if (dropInsertion >= count)
            y = visualRect(previewModel->index(count - 1)).bottom() + 1;
        else
            y = visualRect(previewModel->index(dropInsertion)).top();
        y = qBound(1, y, viewport()->height() - 2);
        QPainter painter(viewport());
        const QColor accent = palette().color(QPalette::Highlight);
        painter.setPen(QPen(accent, 2));
        painter.drawLine(3, y, viewport()->width() - 4, y);
    }

private:
    struct RowHit {
        QModelIndex index;
        RowControl control = RowControl::None;
    };

    RowHit hitAt(const QPoint &pos) const
    {
        RowHit hit;
        if (previewModel == nullptr)
            return hit;
        hit.index = indexAt(pos);
        if (!hit.index.isValid())
            return hit;
        const PreviewRowGeometry geometry = previewRowGeometry(*previewModel, hit.index.row(), visualRect(hit.index),
                                                               fontMetrics());
        if (geometry.handle.contains(pos)) {
            hit.control = RowControl::Handle;
        } else if (geometry.more.contains(pos)) {
            hit.control = RowControl::More;
        } else if (geometry.content.contains(pos)) {
            for (const auto &cell : geometry.cells) {
                if (cell.first == PreviewColumn::Saved || cell.first == PreviewColumn::Deleted) {
                    if (cell.second.contains(pos)) {
                        hit.control = cell.first == PreviewColumn::Saved ? RowControl::Saved : RowControl::Deleted;
                        break;
                    }
                }
            }
        }
        return hit;
    }

    bool dragFrom(const QMimeData *mime, int *row) const
    {
        if (mime == nullptr || !mime->hasFormat(QLatin1String(kPreviewRowMime)) || previewModel == nullptr)
            return false;
        bool ok = false;
        const int from = QString::fromLatin1(mime->data(QLatin1String(kPreviewRowMime))).toInt(&ok);
        if (!ok || from < 0 || from >= previewModel->rowCount())
            return false;
        *row = from;
        return true;
    }

    int insertionAt(int y) const
    {
        if (previewModel == nullptr)
            return 0;
        const int count = previewModel->rowCount();
        for (int row = 0; row < count; ++row) {
            const QRect rect = visualRect(previewModel->index(row));
            if (y < rect.center().y())
                return row;
        }
        return count;
    }

    void updateDropTarget(const QPoint &pos, int from)
    {
        if (previewModel == nullptr || from < 0 || from >= previewModel->rowCount()) {
            clearDropTarget();
            return;
        }
        const int count = previewModel->rowCount();
        const int insertion = insertionAt(pos.y());
        int target = insertion > from ? insertion - 1 : insertion;
        target = qBound(0, target, qMax(0, count - 1));
        dropFrom = from;
        if (target == from) {
            dropInsertion = -1;
            dropTarget = -1;
        } else {
            dropInsertion = insertion;
            dropTarget = target;
        }
        viewport()->update();
    }

    void clearDropTarget()
    {
        if (dropFrom == -1 && dropInsertion == -1 && dropTarget == -1)
            return;
        dropFrom = -1;
        dropInsertion = -1;
        dropTarget = -1;
        viewport()->update();
    }

    void setPressed(int row, RowControl control)
    {
        pressedRow = row;
        pressedControl = control;
        if (cachedDelegate != nullptr)
            cachedDelegate->setPressed(pressedRow, pressedControl);
        viewport()->update();
    }

    void clearPressed()
    {
        if (pressedRow == -1 && pressedControl == RowControl::None)
            return;
        pressedRow = -1;
        pressedControl = RowControl::None;
        if (cachedDelegate != nullptr)
            cachedDelegate->setPressed(-1, RowControl::None);
        viewport()->update();
    }

    MergePreviewModel *previewModel = nullptr;
    PreviewDelegate *cachedDelegate = nullptr;
    bool dragArmed = false;
    bool pageClickArmed = false;
    int pageClickRow = -1;
    bool orderEditingEnabled = true;
    int hoverRow = -1;
    RowControl hoverControl = RowControl::None;
    int pressedRow = -1;
    RowControl pressedControl = RowControl::None;
    int dropFrom = -1;
    int dropInsertion = -1;
    int dropTarget = -1;
};

class MergePreviewSettingsDialog : public QDialog
{
public:
    MergePreviewSettingsDialog(const MergePreviewLayout &layout, QWidget *parent)
        : QDialog(parent)
    {
        setObjectName(QStringLiteral("duplPreviewSettingsDialog"));
        setWindowTitle(tr("Merge preview settings"));
        setStyleSheet(QStringLiteral(
                "QPushButton { min-height: 26px; padding: 0 12px; border: 1px solid palette(mid);"
                " border-radius: 6px; background: palette(button); color: palette(text); }"
                "QPushButton:hover { border-color: palette(highlight); }"
                "QPushButton:pressed { background: palette(midlight); }"
                "QPushButton:disabled { color: palette(mid); }"));
        auto *root = new QVBoxLayout(this);

        const auto fill = [this, root](const QString &title, const QVector<PreviewColumn> &columns,
                                       QListWidget *&list) {
            auto *group = new QGroupBox(title, this);
            auto *groupLayout = new QVBoxLayout(group);
            list = new QListWidget(group);
            list->setDragDropMode(QAbstractItemView::InternalMove);
            list->setDefaultDropAction(Qt::MoveAction);
            list->setDragEnabled(true);
            list->setAcceptDrops(true);
            list->setDropIndicatorShown(true);
            list->setSelectionMode(QAbstractItemView::SingleSelection);
            for (PreviewColumn column : columns) {
                auto *item = new QListWidgetItem(previewColumnLabel(column), list);
                item->setData(Qt::UserRole, int(column));
            }
            groupLayout->addWidget(list);
            root->addWidget(group);
        };
        fill(tr("Left pane pages: order left to right"), layout.leftColumns, leftList);
        fill(tr("Right pane pages: order left to right"), layout.rightColumns, rightList);

        auto *presets = new QHBoxLayout;
        auto *mirror = new QPushButton(tr("Default sides"), this);
        mirror->setObjectName(QStringLiteral("duplPreviewMirrorPreset"));
        mirror->setToolTip(tr("Put the two mark columns right after the merged number and the thumbnail on each side's outer edge"));
        mirror->setCursor(Qt::PointingHandCursor);
        auto *same = new QPushButton(tr("Same direction"), this);
        same->setObjectName(QStringLiteral("duplPreviewSamePreset"));
        same->setCursor(Qt::PointingHandCursor);
        presets->addWidget(mirror);
        presets->addWidget(same);
        root->addLayout(presets);
        const auto applyPreset = [this](const QVector<PreviewColumn> &left, const QVector<PreviewColumn> &right) {
            leftList->clear();
            rightList->clear();
            for (PreviewColumn column : left) {
                auto *item = new QListWidgetItem(previewColumnLabel(column), leftList);
                item->setData(Qt::UserRole, int(column));
            }
            for (PreviewColumn column : right) {
                auto *item = new QListWidgetItem(previewColumnLabel(column), rightList);
                item->setData(Qt::UserRole, int(column));
            }
        };
        connect(mirror, &QPushButton::clicked, this, [applyPreset] {
            applyPreset(defaultPreviewColumns(true), defaultPreviewColumns(false));
        });
        connect(same, &QPushButton::clicked, this, [applyPreset] {
            applyPreset(defaultPreviewColumns(true), defaultPreviewColumns(true));
        });

        auto *thumbRow = new QHBoxLayout;
        thumbRow->addWidget(new QLabel(tr("Thumbnail size"), this));
        auto *thumb = new QSpinBox(this);
        thumb->setObjectName(QStringLiteral("duplPreviewThumbnailSize"));
        thumb->setRange(32, 128);
        thumb->setSingleStep(8);
        thumb->setValue(layout.thumbnailSize);
        thumbRow->addWidget(thumb, 1);
        root->addLayout(thumbRow);

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        root->addWidget(buttons);
        thumbnail = thumb;
    }

    MergePreviewLayout result() const
    {
        MergePreviewLayout value;
        value.leftColumns = readList(leftList);
        value.rightColumns = readList(rightList);
        value.thumbnailSize = thumbnail->value();
        return value;
    }

private:
    static QVector<PreviewColumn> readList(const QListWidget *list)
    {
        QVector<PreviewColumn> columns;
        for (int row = 0; row < list->count(); ++row)
            columns.append(static_cast<PreviewColumn>(list->item(row)->data(Qt::UserRole).toInt()));
        return columns;
    }

    QListWidget *leftList = nullptr;
    QListWidget *rightList = nullptr;
    QSpinBox *thumbnail = nullptr;
};

} // namespace

PreviewRowGeometry previewRowGeometry(const MergePreviewModel &model, int row, const QRect &rect,
                                      const QFontMetrics &metrics)
{
    PreviewRowGeometry result;
    const int actionTop = rect.top() + qMax(0, (rect.height() - kPreviewActionSize) / 2);
    result.handle = QRect(rect.left() + kPreviewEdgeInset, actionTop, kPreviewActionSize, kPreviewActionSize);
    result.more = QRect(rect.right() + 1 - kPreviewEdgeInset - kPreviewActionSize, actionTop,
                        kPreviewActionSize, kPreviewActionSize);

    const bool leftPane = model.isLeftPane(model.pageAt(row));
    const QVector<PreviewColumn> columns = model.columnsFor(leftPane);
    const MergePreviewLayout &layout = model.previewLayout();
    const int contentLeft = result.handle.x() + result.handle.width() + kPreviewColumnSpacing;
    const int contentRight = result.more.x() - kPreviewColumnSpacing;
    const int available = qMax(0, contentRight - contentLeft);
    result.content = QRect(contentLeft, rect.top(), available, rect.height());

    const int gaps = kPreviewColumnSpacing * qMax(0, columns.size() - 1);
    int naturalFixed = 0;
    int compactFixed = 0;
    bool hasThumbnail = false;
    for (PreviewColumn column : columns) {
        if (column == PreviewColumn::Thumbnail) {
            hasThumbnail = true;
        } else {
            naturalFixed += columnWidth(column, 0, model, metrics);
            compactFixed += columnCompactWidth(column, model, metrics);
        }
    }
    int thumbnailWidth = 0;
    bool compact = false;
    if (hasThumbnail) {
        const int naturalRoom = available - gaps - naturalFixed;
        if (naturalRoom >= layout.thumbnailSize) {
            thumbnailWidth = layout.thumbnailSize;
        } else if (naturalRoom >= kPreviewMinThumbnailWidth) {
            thumbnailWidth = naturalRoom;
        } else {
            compact = true;
            thumbnailWidth = qBound(0, available - gaps - compactFixed, layout.thumbnailSize);
        }
    }

    const int fixedWidth = compact ? compactFixed : naturalFixed;
    int totalWidth = fixedWidth + (hasThumbnail ? thumbnailWidth : 0) + gaps;
    int x = leftPane ? contentLeft : contentRight - totalWidth;
    for (PreviewColumn column : columns) {
        const int width = column == PreviewColumn::Thumbnail
                ? thumbnailWidth
                : (compact ? columnCompactWidth(column, model, metrics)
                           : columnWidth(column, 0, model, metrics));
        result.cells.append(qMakePair(column, QRect(x, rect.top() + 2, width, rect.height() - 4)));
        x += width + kPreviewColumnSpacing;
    }
    return result;
}

int previewOrdinalColumnWidth(const QFontMetrics &metrics, int exportedCount)
{
    const int digits = previewDigits(exportedCount);
    const QString sample(digits, QLatin1Char('0'));
    return qMax(kPreviewMinOrdinalWidth, metrics.horizontalAdvance(sample) + kPreviewColumnPadding);
}

int previewPageNumberColumnWidth(const QFontMetrics &metrics, int maxSourcePageNumber)
{
    const QString sample = QString::number(qMax(1, maxSourcePageNumber));
    return qMax(kPreviewMinPageNumberWidth, metrics.horizontalAdvance(sample) + kPreviewColumnPadding);
}

QVector<PreviewColumn> defaultPreviewColumns(bool leftPane)
{
    // Both sides put the two marks straight after the merged number; only the outer column
    // (thumbnail on the left, source page on the right) differs.
    if (leftPane) {
        return { PreviewColumn::Ordinal, PreviewColumn::Saved, PreviewColumn::Deleted,
                 PreviewColumn::Thumbnail, PreviewColumn::PageNumber };
    }
    return { PreviewColumn::Ordinal, PreviewColumn::Saved, PreviewColumn::Deleted,
             PreviewColumn::PageNumber, PreviewColumn::Thumbnail };
}

MergePreviewLayout defaultMergePreviewLayout()
{
    MergePreviewLayout layout;
    layout.leftColumns = defaultPreviewColumns(true);
    layout.rightColumns = defaultPreviewColumns(false);
    layout.thumbnailSize = 56;
    return layout;
}

QString previewColumnsToString(const QVector<PreviewColumn> &columns)
{
    QStringList parts;
    for (PreviewColumn column : columns)
        parts.append(QString::number(int(column)));
    return parts.join(QLatin1Char(','));
}

QVector<PreviewColumn> previewColumnsFromStored(const QString &text, bool leftPane)
{
    if (text.trimmed().isEmpty())
        return defaultPreviewColumns(leftPane);
    const QVector<PreviewColumn> columns = previewColumnsFromString(text, leftPane);
    const QVector<PreviewColumn> oldLeft { PreviewColumn::Ordinal, PreviewColumn::Thumbnail,
                                           PreviewColumn::PageNumber, PreviewColumn::Saved,
                                           PreviewColumn::Deleted };
    const QVector<PreviewColumn> oldRight { PreviewColumn::Ordinal, PreviewColumn::Deleted,
                                            PreviewColumn::Saved, PreviewColumn::PageNumber,
                                            PreviewColumn::Thumbnail };
    const QVector<PreviewColumn> previousRight { PreviewColumn::Ordinal, PreviewColumn::PageNumber,
                                                 PreviewColumn::Saved, PreviewColumn::Deleted,
                                                 PreviewColumn::Thumbnail };
    if (leftPane) {
        if (columns == oldLeft)
            return defaultPreviewColumns(true);
    } else if (columns == oldRight || columns == previousRight) {
        return defaultPreviewColumns(false);
    }
    return columns;
}

QVector<PreviewColumn> previewColumnsFromString(const QString &text, bool leftPane)
{
    QVector<PreviewColumn> columns;
    for (const QString &part : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        bool ok = false;
        const int value = part.trimmed().toInt(&ok);
        if (ok && value >= int(PreviewColumn::Ordinal) && value <= int(PreviewColumn::Deleted) && !columns.contains(static_cast<PreviewColumn>(value)))
            columns.append(static_cast<PreviewColumn>(value));
    }
    if (columns.size() != 5)
        return defaultPreviewColumns(leftPane);
    return columns;
}

QString previewColumnLabel(PreviewColumn column)
{
    switch (column) {
    case PreviewColumn::Ordinal:
        return QObject::tr("Merged page number");
    case PreviewColumn::Thumbnail:
        return QObject::tr("Thumbnail");
    case PreviewColumn::PageNumber:
        return QObject::tr("Source page");
    case PreviewColumn::Saved:
        return QObject::tr("Keep mark");
    case PreviewColumn::Deleted:
        return QObject::tr("Delete mark");
    }
    return QString();
}

MergePreviewModel::MergePreviewModel(QObject *parent)
    : QAbstractListModel(parent), layout(defaultMergePreviewLayout())
{
}

void MergePreviewModel::setContext(Session *value, bool leftIsA, ExportContent rule, PageLoader loader)
{
    const bool hasBooks = value != nullptr && value->hasBooks();
    const QString bookA = hasBooks ? value->bookPath(Book::A) : QString();
    const QString bookB = hasBooks ? value->bookPath(Book::B) : QString();
    const int pageCountA = hasBooks ? value->pageCount(Book::A) : -1;
    const int pageCountB = hasBooks ? value->pageCount(Book::B) : -1;
    if (bookA != cachedBookA || bookB != cachedBookB || pageCountA != cachedPageCountA ||
        pageCountB != cachedPageCountB) {
        clearThumbnails();
        cachedBookA = bookA;
        cachedBookB = bookB;
        cachedPageCountA = pageCountA;
        cachedPageCountB = pageCountB;
    }
    session = value;
    this->leftIsA = leftIsA;
    content = rule;
    pageLoader = std::move(loader);
    if (session != nullptr && session->hasBooks()) {
        const Book leftBook = leftIsA ? Book::A : Book::B;
        session->ensureExportOrder(leftBook);
    }
    refresh();
}

void MergePreviewModel::setExportContent(ExportContent value)
{
    if (content == value)
        return;
    content = value;
    rebuildOrdinals();
    if (!rows.isEmpty())
        emit dataChanged(index(0), index(rows.size() - 1),
                         { OrdinalRole, ExportedRole, SavedRole, DeletedRole });
    emit exportContentChanged(content);
}

void MergePreviewModel::setLayout(const MergePreviewLayout &value)
{
    if (layout == value)
        return;
    const bool thumbChanged = layout.thumbnailSize != value.thumbnailSize;
    layout = value;
    if (thumbChanged)
        clearThumbnails();
    emit previewLayoutChanged();
    if (!rows.isEmpty())
        emit dataChanged(index(0), index(rows.size() - 1));
}

void MergePreviewModel::clearThumbnails()
{
    thumbnailCache.clear();
}

void MergePreviewModel::rebuildOrdinals()
{
    ordinals.fill(-1, rows.size());
    totalOrdinals = 0;
    if (session == nullptr)
        return;
    for (int row = 0; row < rows.size(); ++row) {
        const PageRef &page = rows.at(row);
        if (session->isDeleted(page))
            continue;
        if (content == ExportContent::SavedOnly && !session->isSaved(page))
            continue;
        ordinals[row] = ++totalOrdinals;
    }
}

void MergePreviewModel::refresh()
{
    QVector<PageRef> next;
    if (session != nullptr && session->hasBooks()) {
        const Book leftBook = leftIsA ? Book::A : Book::B;
        session->ensureExportOrder(leftBook);
        next = session->exportOrder();
    }
    if (next != rows) {
        bool permutation = next.size() == rows.size();
        if (permutation) {
            QSet<PageRef> oldPages;
            oldPages.reserve(rows.size());
            for (const PageRef &page : rows)
                oldPages.insert(page);
            for (const PageRef &page : next) {
                if (!oldPages.contains(page)) {
                    permutation = false;
                    break;
                }
            }
        }
        if (permutation) {
            // A reorder keeps the same pages: persistent indexes follow each page to its new
            // row, so the view keeps its current row and scroll position instead of resetting.
            QHash<PageRef, int> nextRow;
            nextRow.reserve(next.size());
            for (int row = 0; row < next.size(); ++row)
                nextRow.insert(next.at(row), row);
            QModelIndexList oldIndexes;
            QModelIndexList newIndexes;
            const QModelIndexList persistent = persistentIndexList();
            for (const QModelIndex &persistentIndex : persistent) {
                if (persistentIndex.column() != 0 || persistentIndex.row() < 0 || persistentIndex.row() >= rows.size())
                    continue;
                const int newRow = nextRow.value(rows.at(persistentIndex.row()), -1);
                if (newRow < 0)
                    continue;
                oldIndexes.append(persistentIndex);
                newIndexes.append(index(newRow, 0));
            }
            emit layoutAboutToBeChanged({ }, VerticalSortHint);
            rows = next;
            ordinals.fill(-1, rows.size());
            rebuildOrdinals();
            if (!oldIndexes.isEmpty())
                changePersistentIndexList(oldIndexes, newIndexes);
            emit layoutChanged({ }, VerticalSortHint);
            if (!rows.isEmpty())
                emit dataChanged(index(0), index(rows.size() - 1),
                                 { OrdinalRole, ExportedRole, SavedRole, DeletedRole, LeftPaneRole });
            return;
        }
        beginResetModel();
        rows = next;
        ordinals.fill(-1, rows.size());
        rebuildOrdinals();
        endResetModel();
        return;
    }
    rebuildOrdinals();
    if (!rows.isEmpty())
        emit dataChanged(index(0), index(rows.size() - 1),
                         { OrdinalRole, ExportedRole, SavedRole, DeletedRole, LeftPaneRole });
}

QVector<PageRef> MergePreviewModel::exportedPages() const
{
    QVector<PageRef> result;
    if (session == nullptr)
        return result;
    for (const PageRef &page : rows) {
        if (session->isDeleted(page))
            continue;
        if (content == ExportContent::SavedOnly && !session->isSaved(page))
            continue;
        result.append(page);
    }
    return result;
}

bool MergePreviewModel::isLeftPane(const PageRef &page) const
{
    return (page.book == Book::A) == leftIsA;
}

QVector<PreviewColumn> MergePreviewModel::columnsFor(bool leftPane) const
{
    return leftPane ? layout.leftColumns : layout.rightColumns;
}

int MergePreviewModel::selectedCount(Book book, ExportContent rule) const
{
    if (session == nullptr)
        return 0;
    int count = 0;
    for (int page = 0; page < session->pageCount(book); ++page) {
        const PageRef ref { book, page };
        if (session->isDeleted(ref))
            continue;
        if (rule == ExportContent::SavedOnly && !session->isSaved(ref))
            continue;
        ++count;
    }
    return count;
}

int MergePreviewModel::notDeletedCount(Book book) const
{
    if (session == nullptr)
        return 0;
    int count = 0;
    for (int page = 0; page < session->pageCount(book); ++page) {
        if (!session->isDeleted({ book, page }))
            ++count;
    }
    return count;
}

int MergePreviewModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : rows.size();
}

QVariant MergePreviewModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rows.size() || session == nullptr)
        return { };
    const PageRef page = rows.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        return QStringLiteral("%1:%2").arg(page.book == Book::A ? QStringLiteral("L") : QStringLiteral("R")).arg(page.page + 1);
    case OrdinalRole:
        return ordinals.value(index.row(), -1);
    case SavedRole:
        return session->isSaved(page);
    case DeletedRole:
        return session->isDeleted(page);
    case ExportedRole:
        return ordinals.value(index.row(), -1) > 0;
    case LeftPaneRole:
        return isLeftPane(page);
    case Qt::DecorationRole:
        return thumbnailFor(page);
    case PageRefRole:
        return QVariant::fromValue(page);
    default:
        return { };
    }
}

Qt::ItemFlags MergePreviewModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return canReorder ? Qt::ItemIsDropEnabled : Qt::NoItemFlags;
    Qt::ItemFlags result = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (canReorder)
        result |= Qt::ItemIsDragEnabled;
    // Rows themselves are never drop targets: the list reorders between rows, so a drop over a
    // row resolves to the gap above or below it and the empty area below the last row is valid.
    return result;
}

QStringList MergePreviewModel::mimeTypes() const
{
    return { QLatin1String(kPreviewRowMime) };
}

QMimeData *MergePreviewModel::mimeData(const QModelIndexList &indexes) const
{
    auto *data = new QMimeData;
    if (!indexes.isEmpty())
        data->setData(QLatin1String(kPreviewRowMime), QByteArray::number(indexes.first().row()));
    return data;
}

Qt::DropActions MergePreviewModel::supportedDragActions() const
{
    return Qt::MoveAction;
}

Qt::DropActions MergePreviewModel::supportedDropActions() const
{
    return Qt::MoveAction;
}

QPixmap MergePreviewModel::thumbnailFor(const PageRef &page) const
{
    const auto found = thumbnailCache.constFind(page);
    if (found != thumbnailCache.constEnd())
        return *found;
    QPixmap pixmap;
    if (pageLoader) {
        const QByteArray bytes = pageLoader(page);
        if (!bytes.isEmpty()) {
            QBuffer buffer;
            buffer.setData(bytes);
            buffer.open(QIODevice::ReadOnly);
            QImageReader reader(&buffer);
            reader.setDecideFormatFromContent(true);
            const QSize target(layout.thumbnailSize, layout.thumbnailSize);
            QSize source = reader.size();
            if (source.isValid())
                reader.setScaledSize(source.scaled(target, Qt::KeepAspectRatio));
            const QImage image = reader.read();
            if (!image.isNull())
                pixmap = QPixmap::fromImage(image);
        }
    }
    thumbnailCache.insert(page, pixmap);
    return pixmap;
}

MergePreviewView::MergePreviewView(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("duplMergePreviewView"));
    setStyleSheet(QStringLiteral(
            "QComboBox#duplPreviewContent { min-height: 26px; border: 1px solid palette(mid);"
            " border-radius: 6px; padding: 1px 8px; background: palette(base); color: palette(text); }"
            "QComboBox#duplPreviewContent:hover { border-color: palette(highlight); }"));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(4);

    auto *bar = new QHBoxLayout;
    bar->setContentsMargins(4, 4, 4, 2);
    bar->setSpacing(4);
    auto *label = new QLabel(tr("Export"), this);
    label->setFocusPolicy(Qt::NoFocus);
    bar->addWidget(label);
    contentCombo = new QComboBox(this);
    contentCombo->setObjectName(QStringLiteral("duplPreviewContent"));
    contentCombo->setFixedHeight(28);
    contentCombo->setFocusPolicy(Qt::NoFocus);
    contentCombo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    contentCombo->setMinimumWidth(0);
    contentCombo->setCursor(Qt::PointingHandCursor);
    contentCombo->setToolTip(tr("Which marked pages the preview counts and the export writes"));
    bar->addWidget(contentCombo, 1);

    auto *reset = new PreviewIconButton(PreviewIcon::ResetOrder, this);
    reset->setObjectName(QStringLiteral("duplPreviewResetOrder"));
    reset->setToolTip(tr("Restore the default order (same page number, left first)"));
    resetButton = reset;
    auto *settings = new PreviewIconButton(PreviewIcon::Settings, this);
    settings->setObjectName(QStringLiteral("duplPreviewSettings"));
    settings->setToolTip(tr("Preview columns and thumbnail size"));
    settingsButton = settings;
    bar->addWidget(resetButton);
    bar->addWidget(settingsButton);
    root->addLayout(bar);

    auto *listView = new PreviewListView(this);
    list = listView;
    list->setMinimumWidth(0);
    list->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    root->addWidget(list, 1);

    connect(contentCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        if (syncingCombo || previewModel == nullptr)
            return;
        const ExportContent selected = static_cast<ExportContent>(contentCombo->currentData().toInt());
        previewModel->setExportContent(selected);
        emit exportContentChanged(selected);
    });
    connect(settingsButton, &QToolButton::clicked, this, &MergePreviewView::openLayoutSettings);
    connect(resetButton, &QToolButton::clicked, this, &MergePreviewView::resetOrderRequested);
    connect(listView, &PreviewListView::markToggleRequested, this, &MergePreviewView::markToggleRequested);
    connect(listView, &PreviewListView::moveRequested, this, &MergePreviewView::moveRequested);
    connect(listView, &PreviewListView::pageChosen, this, &MergePreviewView::pageChosen);
    connect(listView, &PreviewListView::moreRequested, this, [this, listView](int row, const QPoint &globalPos) {
        if (previewModel == nullptr)
            return;
        listView->selectRow(row);
        const int count = previewModel->rowCount();
        auto *menu = new QMenu(this);
        menu->setObjectName(QStringLiteral("duplPreviewRowMenu"));
        const auto addAction = [menu](const QString &text, const QString &name) {
            QAction *action = menu->addAction(text);
            action->setObjectName(name);
            return action;
        };
        QAction *up = addAction(tr("Move up"), QStringLiteral("duplPreviewMoveUp"));
        QAction *down = addAction(tr("Move down"), QStringLiteral("duplPreviewMoveDown"));
        up->setEnabled(row > 0);
        down->setEnabled(row + 1 < count);
        menu->addSeparator();
        QAction *top = addAction(tr("Move to top"), QStringLiteral("duplPreviewMoveTop"));
        QAction *bottom = addAction(tr("Move to bottom"), QStringLiteral("duplPreviewMoveBottom"));
        top->setEnabled(row > 0);
        bottom->setEnabled(row + 1 < count);
        const auto moveTo = [this, row](QAction *action, const std::function<int(int)> &targetFor) {
            connect(action, &QAction::triggered, this, [this, row, targetFor] {
                if (previewModel == nullptr)
                    return;
                const int count = previewModel->rowCount();
                if (row < 0 || row >= count)
                    return;
                const int resolved = qBound(0, targetFor(count), qMax(0, count - 1));
                if (resolved != row)
                    emit moveRequested(row, resolved);
            });
        };
        moveTo(up, [row](int) { return row - 1; });
        moveTo(down, [row](int) { return row + 1; });
        moveTo(top, [](int) { return 0; });
        moveTo(bottom, [](int count) { return count - 1; });
        connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
        menu->popup(globalPos);
    });
}

QSize MergePreviewView::sizeHint() const
{
    return QSize(240, 260);
}

QSize MergePreviewView::minimumSizeHint() const
{
    return QSize(0, 100);
}

void MergePreviewView::setModel(MergePreviewModel *model)
{
    if (previewModel == model)
        return;
    if (previewModel != nullptr)
        previewModel->disconnect(this);
    previewModel = model;
    if (previewModel != nullptr)
        previewModel->setReorderEnabled(orderEditingEnabled);
    auto *listView = static_cast<PreviewListView *>(list);
    listView->setPreviewModel(model);
    if (model != nullptr) {
        connect(model, &MergePreviewModel::exportContentChanged, this, [this](ExportContent) { syncContentCombo(); });
        connect(model, &MergePreviewModel::previewLayoutChanged, this, [this] {
            list->doItemsLayout();
            list->viewport()->update();
        });
        connect(model, &QAbstractItemModel::layoutChanged, this, [this](const QList<QPersistentModelIndex> &, QAbstractItemModel::LayoutChangeHint) {
            QTimer::singleShot(0, this, [this] {
                if (list == nullptr)
                    return;
                const QModelIndex current = list->currentIndex();
                if (current.isValid())
                    list->scrollTo(current, QAbstractItemView::EnsureVisible);
            });
        });
        connect(model, &QAbstractItemModel::modelReset, this, &MergePreviewView::updateEmptyState);
    }
    syncContentCombo();
    updateEmptyState();
}

void MergePreviewView::setOrderEditingEnabled(bool enabled)
{
    orderEditingEnabled = enabled;
    if (previewModel != nullptr)
        previewModel->setReorderEnabled(enabled);
    resetButton->setEnabled(enabled);
    static_cast<PreviewListView *>(list)->setOrderEditingEnabled(enabled);
}

void MergePreviewView::syncContentCombo()
{
    if (contentCombo == nullptr)
        return;
    syncingCombo = true;
    contentCombo->clear();
    contentCombo->addItem(tr("All not deleted"), int(ExportContent::NotDeleted));
    contentCombo->addItem(tr("Only kept"), int(ExportContent::SavedOnly));
    const ExportContent current = previewModel == nullptr ? ExportContent::NotDeleted : previewModel->exportContent();
    contentCombo->setCurrentIndex(contentCombo->findData(int(current)));
    syncingCombo = false;
}

void MergePreviewView::openLayoutSettings()
{
    if (previewModel == nullptr)
        return;
    MergePreviewSettingsDialog dialog(previewModel->previewLayout(), this);
    if (dialog.exec() == QDialog::Accepted)
        previewModel->setLayout(dialog.result());
}

void MergePreviewView::updateEmptyState()
{
    if (list != nullptr)
        list->scrollToTop();
}

} // namespace Dupl
} // namespace Compare
} // namespace YACReader

#include "dupl_merge_preview.moc"
