#include "search_history_popup.h"

#include "search_filter_items.h"
#include "search_history_store.h"

#include <QAbstractItemModel>
#include <QApplication>
#include <QCoreApplication>
#include <QFont>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>

#include <functional>
#include <utility>

namespace {

constexpr int RowPadding = 8;
constexpr int RemoveWidth = 28;

enum ActionKind {
    QueryAction = 0,
    SyntaxAction = 1,
    SaveAsSmartListAction = 2,
};

// Draws the row text and the little "x" that deletes that entry, and reports the click on the
// "x" without changing the current row. Items are painted, not given a widget: the history can
// hold thousands of entries.
class HistoryDelegate : public QStyledItemDelegate
{
public:
    using RemoveHandler = std::function<void(int)>;

    HistoryDelegate(QObject *parent, RemoveHandler remove)
        : QStyledItemDelegate(parent), remove(std::move(remove))
    {
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        opt.text.clear();

        const QWidget *widget = option.widget;
        QStyle *style = widget != nullptr ? widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);

        const bool selected = option.state & QStyle::State_Selected;
        const QRect textRect = option.rect.adjusted(RowPadding, 0, -RemoveWidth, 0);
        const QString text = index.data(Qt::DisplayRole).toString();

        painter->save();
        painter->setPen(opt.palette.color(selected ? QPalette::HighlightedText : QPalette::Text));
        painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                          opt.fontMetrics.elidedText(text, Qt::ElideRight, textRect.width()));

        painter->setPen(opt.palette.color(selected ? QPalette::HighlightedText : QPalette::Mid));
        painter->drawText(removeRect(option), Qt::AlignCenter, QStringLiteral("\u00D7"));
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        Q_UNUSED(index)
        return QSize(option.rect.width(), qMax(24, option.fontMetrics.height() + 8));
    }

    bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option, const QModelIndex &index) override
    {
        if (event->type() == QEvent::MouseButtonRelease) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::LeftButton && removeRect(option).contains(mouse->pos())) {
                remove(index.row());
                return true;
            }
        }

        return QStyledItemDelegate::editorEvent(event, model, option, index);
    }

private:
    static QRect removeRect(const QStyleOptionViewItem &option)
    {
        return QRect(option.rect.right() - RemoveWidth + 4, option.rect.top(),
                     RemoveWidth - 8, option.rect.height());
    }

    RemoveHandler remove;
};

QString translate(const char *text)
{
    return QCoreApplication::translate("LibraryWindow", text);
}

}

namespace SearchHistory {

Popup::Popup(QLineEdit *editor, Store *store, QSettings *settings, QWidget *parent)
    : QFrame(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint | Qt::WindowDoesNotAcceptFocus), editor(editor), store(store), settings(settings)
{
    setObjectName(QStringLiteral("searchHistoryPopup"));
    // A window shown without activating, and one that follows the palette and font of the
    // window it belongs to: the popup is a top-level window, so neither comes for free.
    // WindowDoesNotAcceptFocus is what keeps a click on a row from activating the popup and
    // taking the focus, and the keyboard, away from the line edit.
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_WindowPropagation);
    setFocusPolicy(Qt::NoFocus);
    setFocusProxy(editor);
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);

    buildLayout();
    rebuildActions(true);

    if (editor != nullptr) {
        editor->installEventFilter(this);
        connect(editor, &QObject::destroyed, this, [this] {
            this->editor = nullptr;
            hidePopup();
        });
    }
    qApp->installEventFilter(this);
}

Popup::~Popup()
{
    qApp->removeEventFilter(this);
    if (editor != nullptr)
        editor->removeEventFilter(this);
}

QListWidget *Popup::historyList() const
{
    return list;
}

void Popup::buildLayout()
{
    title = new QLabel(translate("Search history"), this);
    QFont titleFont = title->font();
    titleFont.setBold(true);
    title->setFont(titleFont);
    title->setContentsMargins(10, 6, 10, 4);

    list = new QListWidget(this);
    list->setFocusPolicy(Qt::NoFocus);
    list->setCursor(Qt::PointingHandCursor);
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setFrameShape(QFrame::NoFrame);
    list->setUniformItemSizes(true);
    historyDelegate = new HistoryDelegate(list, [this](int row) {
        auto *item = list->item(row);
        if (item == nullptr)
            return;

        const auto entry = item->text();
        // The delegate is handling an event of the row it deletes: the model cannot change
        // underneath it, so the removal runs once the event is done.
        QTimer::singleShot(0, this, [this, entry] {
            store->removeAt(store->items().indexOf(entry));
            refresh();
        });
    });
    list->setItemDelegate(historyDelegate);

    clearButton = new QPushButton(translate("Clear search history"), this);
    clearButton->setFlat(true);
    clearButton->setCursor(Qt::PointingHandCursor);
    clearButton->setFocusPolicy(Qt::NoFocus);
    clearButton->setStyleSheet(QStringLiteral(
            "QPushButton { text-align: left; padding: 4px 10px; border: none; }"
            "QPushButton:hover { background: palette(highlight); color: palette(highlighted-text); }"));
    connect(clearButton, &QPushButton::clicked, this, [this] {
        store->clear();
        refresh();
    });

    separator = new QFrame(this);
    separator->setFrameShape(QFrame::HLine);
    separator->setFrameShadow(QFrame::Sunken);

    actionsList = new QListWidget(this);
    actionsList->setFocusPolicy(Qt::NoFocus);
    actionsList->setCursor(Qt::PointingHandCursor);
    actionsList->setSelectionMode(QAbstractItemView::SingleSelection);
    actionsList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    actionsList->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    actionsList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    actionsList->setFrameShape(QFrame::NoFrame);

    connect(list, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        chooseHistoryRow(list->row(item));
    });
    connect(actionsList, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        chooseActionRow(actionsList->row(item));
    });

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 6, 0, 6);
    layout->setSpacing(0);
    layout->addWidget(title);
    layout->addWidget(list);
    layout->addWidget(clearButton);
    layout->addWidget(separator);
    layout->addWidget(actionsList);
}

void Popup::rebuildActions(bool withFilters)
{
    actionsList->clear();

    // The four quick filters only make sense while the field is empty: once something is
    // typed the list is filtering, and only the two actions stay at the bottom.
    if (withFilters) {
        for (const auto &filter : searchFilterItems(settings)) {
            auto *item = new QListWidgetItem(filter.label, actionsList);
            item->setData(Qt::UserRole, filter.query);
            item->setData(Qt::UserRole + 1, QueryAction);
        }
    }

    auto *syntax = new QListWidgetItem(translate("Search syntax…"), actionsList);
    syntax->setData(Qt::UserRole + 1, SyntaxAction);

    auto *save = new QListWidgetItem(translate("Save as smart list…"), actionsList);
    save->setData(Qt::UserRole + 1, SaveAsSmartListAction);

    const int rowHeight = qMax(24, fontMetrics().height() + 8);
    actionsList->setFixedHeight(actionsList->count() * rowHeight + 2 * actionsList->frameWidth());
}

void Popup::showUnder(QWidget *anchor)
{
    if (anchor == nullptr || editor == nullptr || !store->enabled() || !editor->isEnabled())
        return;

    refresh();

    // Nothing left to offer for what is typed: do not open an empty window.
    if (list->count() == 0 && !tokens(editor->text()).isEmpty())
        return;

    const QRect screenRect = anchor->screen()->availableGeometry();
    const int maxWidth = qMax(240, screenRect.width() - 16);
    const int popupWidth = qMin(qMax(anchor->width(), 320), maxWidth);
    setFixedWidth(popupWidth);

    const QPoint below = anchor->mapToGlobal(QPoint(0, anchor->height()));
    const int maxHeight = qMax(120, screenRect.bottom() - below.y() - 8);
    updateHeights(maxHeight);

    const int x = qBound(screenRect.left() + 8, below.x(), screenRect.right() - popupWidth - 8);
    move(x, below.y());

    show();
    raise();
}

void Popup::refresh()
{
    filterBy(editor != nullptr ? editor->text() : QString());
}

void Popup::filterBy(const QString &text)
{
    const auto filterTokens = tokens(text);
    const auto entries = store->items();

    activeRow = -1;
    list->clear();
    for (const auto &entry : entries) {
        if (!matches(entry, filterTokens))
            continue;

        auto *item = new QListWidgetItem(entry, list);
        item->setToolTip(entry);
    }

    const bool hasHistory = list->count() > 0;
    title->setVisible(hasHistory);
    list->setVisible(hasHistory);
    clearButton->setEnabled(!entries.isEmpty());

    const bool filtering = !filterTokens.isEmpty();
    // The two actions stay reachable while the history is filtered: a typed query is exactly
    // what "Save as smart list…" is for. The four quick filters only belong to an empty field.
    rebuildActions(!filtering);
    separator->setVisible(true);
    actionsList->setVisible(true);

    if (!isVisible())
        return;

    if (filtering && list->count() == 0) {
        // The typed text no longer matches anything: the popup folds away, the typing goes on.
        hidePopup();
        return;
    }

    const QRect screenRect = screen()->availableGeometry();
    updateHeights(qMax(120, screenRect.bottom() - y() - 8));
}

void Popup::updateHeights(int maxHeight)
{
    const int rowHeight = list->count() > 0 ? qMax(24, list->sizeHintForRow(0))
                                            : qMax(24, fontMetrics().height() + 8);

    int rows = qMin(list->count(), MaxVisibleRows);
    list->setFixedHeight(rows * rowHeight + 2 * list->frameWidth());

    const int actionRowHeight = actionsList->count() > 0 ? qMax(24, actionsList->sizeHintForRow(0))
                                                         : rowHeight;
    actionsList->setFixedHeight(actionsList->count() * actionRowHeight + 2 * actionsList->frameWidth());

    adjustSize();
    while (rows > 0 && height() > maxHeight) {
        --rows;
        list->setFixedHeight(rows * rowHeight + 2 * list->frameWidth());
        adjustSize();
    }
}

int Popup::historyRows() const
{
    return list->count();
}

int Popup::actionRows() const
{
    return actionsList->count();
}

int Popup::totalRows() const
{
    return historyRows() + actionRows();
}

void Popup::moveActive(int delta)
{
    const int total = totalRows();
    if (total == 0)
        return;

    if (activeRow < 0)
        activeRow = delta > 0 ? 0 : total - 1;
    else
        activeRow = qBound(0, activeRow + delta, total - 1);

    selectActiveRow();
}

void Popup::selectActiveRow()
{
    if (activeRow < 0) {
        list->setCurrentRow(-1);
        actionsList->setCurrentRow(-1);
        return;
    }

    if (activeRow < historyRows()) {
        actionsList->setCurrentRow(-1);
        list->setCurrentRow(activeRow);
        list->scrollToItem(list->item(activeRow));
    } else {
        list->setCurrentRow(-1);
        const int row = activeRow - historyRows();
        actionsList->setCurrentRow(row);
        actionsList->scrollToItem(actionsList->item(row));
    }
}

void Popup::chooseHistoryRow(int row)
{
    if (row < 0 || row >= list->count())
        return;

    const auto query = list->item(row)->text();
    hidePopup();
    // Choosing an entry is using it: it moves back to the front of the history.
    store->record(query);
    emit queryChosen(query);
}

void Popup::chooseActionRow(int row)
{
    auto *item = actionsList->item(row);
    if (item == nullptr)
        return;

    const int kind = item->data(Qt::UserRole + 1).toInt();
    const auto query = item->data(Qt::UserRole).toString();

    hidePopup();

    switch (kind) {
    case QueryAction:
        emit queryChosen(query);
        break;
    case SyntaxAction:
        emit syntaxHelpRequested();
        break;
    case SaveAsSmartListAction:
        emit saveAsSmartListRequested();
        break;
    default:
        break;
    }
}

void Popup::hidePopup()
{
    activeRow = -1;
    if (list != nullptr)
        list->setCurrentRow(-1);
    if (actionsList != nullptr)
        actionsList->setCurrentRow(-1);
    hide();
}

bool Popup::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == editor) {
        switch (event->type()) {
        case QEvent::KeyPress: {
            if (!isVisible())
                break;

            auto *key = static_cast<QKeyEvent *>(event);
            switch (key->key()) {
            case Qt::Key_Escape:
                hidePopup();
                return true;
            case Qt::Key_Down:
                moveActive(1);
                return true;
            case Qt::Key_Up:
                moveActive(-1);
                return true;
            case Qt::Key_Return:
            case Qt::Key_Enter:
                // Enter with a row chosen applies it; with no row it belongs to the editor,
                // which records the typed text and searches.
                if (activeRow >= 0) {
                    const int row = activeRow;
                    activeRow = -1;
                    if (row < historyRows())
                        chooseHistoryRow(row);
                    else
                        chooseActionRow(row - historyRows());
                    return true;
                }
                break;
            default:
                break;
            }
            break;
        }
        case QEvent::FocusOut:
        case QEvent::Hide:
            hidePopup();
            break;
        default:
            break;
        }

        return QFrame::eventFilter(watched, event);
    }

    if (watched == qApp) {
        if (event->type() == QEvent::ApplicationDeactivate) {
            hidePopup();
        } else if (event->type() == QEvent::MouseButtonPress && isVisible()) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            const QPoint global = mouse->globalPosition().toPoint();
            const QRect editorRect(editor != nullptr ? editor->mapToGlobal(QPoint(0, 0)) : QPoint(0, 0),
                                   editor != nullptr ? editor->size() : QSize());
            if (!frameGeometry().contains(global) && !editorRect.contains(global))
                hidePopup();
        }
        return false;
    }

    return QFrame::eventFilter(watched, event);
}

}
