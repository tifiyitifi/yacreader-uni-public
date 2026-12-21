#include "history_panel.h"

#include "yacreader_global_gui.h"

#include <QDateTime>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

constexpr int RowIndexRole = Qt::UserRole + 1;
constexpr int RowHeight = 60;
constexpr int CoverWidth = 38;
constexpr int CoverHeight = 52;

QString relativeMoment(qint64 seconds)
{
    if (seconds <= 0)
        return { };

    const auto moment = QDateTime::fromSecsSinceEpoch(seconds);
    const auto elapsed = moment.secsTo(QDateTime::currentDateTime());
    if (elapsed < 0)
        return { };
    if (elapsed < 60)
        return HistoryPanel::tr("just now");
    // Short forms on purpose: the panel is narrow, and a plural form per language costs more
    // translation work than the three words it saves.
    if (elapsed < 3600)
        return HistoryPanel::tr("%1 min ago").arg(elapsed / 60);
    if (elapsed < 86400)
        return HistoryPanel::tr("%1 h ago").arg(elapsed / 3600);
    if (elapsed < 86400 * 30)
        return HistoryPanel::tr("%1 d ago").arg(elapsed / 86400);

    return moment.toString(QLocale().dateFormat(QLocale::ShortFormat));
}

// The title of a row: the metadata when the comic has it, the file name otherwise.
QString rowTitle(const HistoryComic &row)
{
    const auto title = row.comic.info.title.toString();
    if (!title.isEmpty())
        return title;

    return QFileInfo(row.comic.file.path).fileName();
}

QString rowDetail(const HistoryComic &row)
{
    QStringList parts;
    const auto series = row.comic.info.series.toString();
    if (!series.isEmpty())
        parts << series;
    const auto number = row.comic.info.number.toString();
    if (!number.isEmpty())
        parts << QStringLiteral("#") + number;

    return parts.join(' ');
}

// Draws the row with its cover, its title and when it was opened. The cover is read from disk
// the first time the row is painted, so a page of a thousand rows only loads what is on screen.
class HistoryRowDelegate : public QStyledItemDelegate
{
public:
    explicit HistoryRowDelegate(QSharedPointer<HistoryPanelData> data, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), data(std::move(data))
    {
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const int row = index.data(RowIndexRole).toInt();
        if (row < 0 || row >= data->rows.size())
            return;

        const auto &entry = data->rows.at(row);
        const bool isCurrent = entry.libraryId == data->currentLibraryId && entry.comic.file.id.value() == quint64(data->currentComicId);

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const auto palette = option.palette;
        QRect rect = option.rect.adjusted(4, 2, -4, -2);

        if (isCurrent || (option.state & QStyle::State_Selected)) {
            QColor background = palette.color(QPalette::Highlight);
            background.setAlpha(isCurrent ? 70 : 110);
            painter->setPen(Qt::NoPen);
            painter->setBrush(background);
            painter->drawRoundedRect(rect, 6, 6);

            if (isCurrent) {
                painter->setBrush(palette.color(QPalette::Highlight));
                painter->drawRoundedRect(QRect(rect.left(), rect.top() + 6, 3, rect.height() - 12), 1.5, 1.5);
            }
        }

        // cover, or a flat placeholder while there is none
        const QRect coverRect(rect.left() + 6, rect.top() + (rect.height() - CoverHeight) / 2, CoverWidth, CoverHeight);
        QPixmap cover;
        if (!entry.coverPath.isEmpty()) {
            auto cached = data->covers.constFind(entry.coverPath);
            if (cached == data->covers.constEnd()) {
                QPixmap loaded;
                if (loaded.load(entry.coverPath)) {
                    loaded = loaded.scaled(CoverWidth, CoverHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                    cached = data->covers.insert(entry.coverPath, loaded);
                } else {
                    // a comic without a cover would try the file again on every paint
                    cached = data->covers.insert(entry.coverPath, QPixmap());
                }
            }
            cover = *cached;
        }

        if (cover.isNull()) {
            painter->setPen(Qt::NoPen);
            QColor placeholder = palette.color(QPalette::Mid);
            placeholder.setAlpha(60);
            painter->setBrush(placeholder);
            painter->drawRoundedRect(coverRect, 3, 3);
        } else {
            painter->drawPixmap(coverRect.topLeft(), cover);
        }

        QRect textRect(coverRect.right() + 8, rect.top() + 6, rect.width() - CoverWidth - 24, rect.height() - 12);

        // the moment of the last opening, on the right of the first line
        const auto moment = relativeMoment(entry.comic.info.lastTimeOpened.toLongLong());
        QFont timeFont = option.font;
        timeFont.setPointSizeF(qMax(7.0, option.font.pointSizeF() - 2.0));
        const QFontMetrics timeMetrics(timeFont);
        const int timeWidth = moment.isEmpty() ? 0 : timeMetrics.horizontalAdvance(moment) + 8;

        QFont titleFont = option.font;
        titleFont.setBold(isCurrent);
        painter->setFont(titleFont);
        const QFontMetrics titleMetrics(titleFont);
        const auto title = titleMetrics.elidedText(rowTitle(entry), Qt::ElideRight, textRect.width() - timeWidth);
        QColor titleColor = palette.color(QPalette::WindowText);
        if (entry.comic.info.read)
            titleColor = palette.color(QPalette::Disabled, QPalette::WindowText);
        painter->setPen(titleColor);
        painter->drawText(QRect(textRect.left(), textRect.top(), textRect.width() - timeWidth, titleMetrics.height()),
                          Qt::AlignLeft | Qt::AlignVCenter, title);

        if (!moment.isEmpty()) {
            painter->setFont(timeFont);
            painter->setPen(palette.color(QPalette::Disabled, QPalette::WindowText));
            painter->drawText(QRect(textRect.right() - timeWidth, textRect.top(), timeWidth, titleMetrics.height()),
                              Qt::AlignRight | Qt::AlignVCenter, moment);
        }

        // the series and number, and the library when the list mixes them
        QString detail = rowDetail(entry);
        if (data->currentLibraryId == 0 && !entry.libraryName.isEmpty())
            detail = detail.isEmpty() ? entry.libraryName : detail + QStringLiteral(" - ") + entry.libraryName;
        else if (!entry.libraryName.isEmpty() && entry.libraryId != data->currentLibraryId)
            detail = detail.isEmpty() ? entry.libraryName : detail + QStringLiteral(" - ") + entry.libraryName;

        // A row with neither metadata nor another library has one line: repeating the file
        // name the title already shows would be noise.
        if (!detail.isEmpty()) {
            QFont detailFont = option.font;
            detailFont.setPointSizeF(qMax(7.0, option.font.pointSizeF() - 1.0));
            painter->setFont(detailFont);
            painter->setPen(palette.color(QPalette::Disabled, QPalette::WindowText));
            const QFontMetrics detailMetrics(detailFont);
            painter->drawText(QRect(textRect.left(), textRect.top() + titleMetrics.height(), textRect.width(), detailMetrics.height()),
                              Qt::AlignLeft | Qt::AlignVCenter,
                              detailMetrics.elidedText(detail, Qt::ElideRight, textRect.width()));
        }

        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return QSize(option.rect.width(), RowHeight);
    }

private:
    QSharedPointer<HistoryPanelData> data;
};

}

HistoryPanel::HistoryPanel(QWidget *parent)
    : QWidget(parent), data(QSharedPointer<HistoryPanelData>::create())
{
    setObjectName(QStringLiteral("historyPanel"));
    // the panel never takes the keyboard from the page: the reader keeps turning pages while
    // it is open, and Tab reaches the list when the user wants it
    setFocusPolicy(Qt::ClickFocus);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);

    auto *header = new QHBoxLayout();
    scopes = new QTabBar(this);
    scopes->addTab(tr("This library"));
    scopes->addTab(tr("All libraries"));
    scopes->setExpanding(true);
    scopes->setDrawBase(false);
    connect(scopes, &QTabBar::currentChanged, this, &HistoryPanel::selectScope);

    closeButton = new QToolButton(this);
    closeButton->setText(QStringLiteral("\u2715"));
    closeButton->setAutoRaise(true);
    closeButton->setToolTip(tr("Close the reading history"));
    connect(closeButton, &QToolButton::clicked, this, &HistoryPanel::closed);

    header->addWidget(scopes, 1);
    header->addWidget(closeButton);
    layout->addLayout(header);

    filter = new QLineEdit(this);
    filter->setPlaceholderText(tr("Filter this page"));
    filter->setClearButtonEnabled(true);
    connect(filter, &QLineEdit::textChanged, this, [this] { fillList(); });
    layout->addWidget(filter);

    list = new QListWidget(this);
    list->setFrameShape(QFrame::NoFrame);
    list->setUniformItemSizes(true);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setItemDelegate(new HistoryRowDelegate(data, list));
    connect(list, &QListWidget::itemActivated, this, &HistoryPanel::activateItem);
    layout->addWidget(list, 1);

    message = new QLabel(this);
    message->setWordWrap(true);
    message->setAlignment(Qt::AlignCenter);
    message->setVisible(false);
    layout->addWidget(message);

    auto *footer = new QHBoxLayout();
    previousButton = new QToolButton(this);
    previousButton->setText(QStringLiteral("\u2039"));
    previousButton->setAutoRaise(true);
    previousButton->setToolTip(tr("Previous page"));
    connect(previousButton, &QToolButton::clicked, this, [this] { showPage(page - 1); });

    nextButton = new QToolButton(this);
    nextButton->setText(QStringLiteral("\u203A"));
    nextButton->setAutoRaise(true);
    nextButton->setToolTip(tr("Next page"));
    connect(nextButton, &QToolButton::clicked, this, [this] { showPage(page + 1); });

    pageLabel = new QLabel(this);
    pageLabel->setAlignment(Qt::AlignCenter);

    footer->addWidget(previousButton);
    footer->addWidget(pageLabel, 1);
    footer->addWidget(nextButton);
    layout->addLayout(footer);

    setMinimumWidth(220);
}

void HistoryPanel::setCurrentComic(qulonglong libraryId, qint64 comicId)
{
    data->currentLibraryId = libraryId;
    data->currentComicId = comicId;

    // The unified list has no library, and its comics are read from every one of them: the
    // panel then only offers the whole history.
    scopes->setTabVisible(0, libraryId != 0);
    if (libraryId == 0 && scopes->currentIndex() == 0)
        scopes->setCurrentIndex(1);

    list->viewport()->update();
}

void HistoryPanel::reload()
{
    showPage(0);
}

void HistoryPanel::selectScope(int index)
{
    Q_UNUSED(index)
    showPage(0);
}

void HistoryPanel::showPage(int newPage)
{
    page = qBound(0, newPage, YACReader::HistoryMaxPagesDefault - 1);

    const quint64 libraryId = scopes->currentIndex() == 0 ? data->currentLibraryId : 0;

    YACReaderLocalClient client;
    QList<HistoryComic> loaded;
    QString error;
    if (!client.requestHistory(libraryId, page * YACReader::HistoryPageSizeDefault, YACReader::HistoryPageSizeDefault, &loaded, &error)) {
        data->rows.clear();
        fillList();
        updateFooter();
        setMessage(error.isEmpty() ? tr("The reading history is not available.") : error);
        return;
    }

    data->rows = loaded;
    // The panel asks for a full page: a page shorter than that is the end of the history, and
    // the pages are capped at ten, so a reader never pages through its whole library.
    hasNextPage = loaded.size() >= YACReader::HistoryPageSizeDefault && page + 1 < YACReader::HistoryMaxPagesDefault;

    message->setVisible(false);
    fillList();
    updateFooter();
    if (data->rows.isEmpty())
        setMessage(tr("Nothing has been read yet."));
}

void HistoryPanel::fillList()
{
    const auto text = filter->text().trimmed();

    list->clear();
    for (int index = 0; index < data->rows.size(); ++index) {
        const auto &entry = data->rows.at(index);
        if (!text.isEmpty()) {
            const auto haystack = rowTitle(entry) + QLatin1Char(' ') + rowDetail(entry) + QLatin1Char(' ') + entry.libraryName + QLatin1Char(' ') + entry.comic.file.fileName;
            if (!haystack.contains(text, Qt::CaseInsensitive))
                continue;
        }

        auto *item = new QListWidgetItem(list);
        item->setData(RowIndexRole, index);
        item->setSizeHint(QSize(0, RowHeight));
        item->setToolTip(rowTitle(entry));
    }

    if (list->count() == 0)
        setMessage(text.isEmpty() ? tr("Nothing has been read yet.") : tr("No comic of this page matches."));
}

void HistoryPanel::updateFooter()
{
    previousButton->setEnabled(page > 0);
    nextButton->setEnabled(hasNextPage);
    pageLabel->setText(tr("Page %1").arg(page + 1));
}

void HistoryPanel::setMessage(const QString &text)
{
    const bool visible = !text.isEmpty();
    message->setText(text);
    message->setVisible(visible);
    list->setVisible(!visible);
}

void HistoryPanel::activateItem(QListWidgetItem *item)
{
    if (item == nullptr)
        return;

    const int row = item->data(RowIndexRole).toInt();
    if (row < 0 || row >= data->rows.size())
        return;

    const auto entry = data->rows.at(row);
    // The tab that is open is the scope of the page, and `page` is the page it came from: the
    // reader walks that one, not the first page of the history.
    emit comicActivated(entry.libraryId, entry.comic.file.id.value(), entry.root,
                        page * YACReader::HistoryPageSizeDefault, scopes->currentIndex() != 0);
}

void HistoryPanel::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)

    // the panel also floats over the page in fullscreen, so it draws its own background
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath path;
    path.addRoundedRect(rect().adjusted(0, 0, -1, -1), 8, 8);
    painter.fillPath(path, palette().color(QPalette::Window));
    painter.setPen(palette().color(QPalette::Mid));
    painter.drawPath(path);
}
