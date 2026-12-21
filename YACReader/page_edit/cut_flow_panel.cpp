#include "cut_flow_panel.h"

#include "configuration.h"

#include <QApplication>
#include <QBuffer>
#include <QDateTime>
#include <QHBoxLayout>
#include <QIcon>
#include <QImageReader>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QSettings>
#include <QShowEvent>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace YACReader {
namespace PageEdit {
namespace {

constexpr int kFlowPadding = 8;
constexpr int kItemSpacing = 6;
constexpr int kMarkGutter = 10;
constexpr int kPrefetchPages = 2;

class CutFlowItemDelegate : public QStyledItemDelegate
{
public:
    explicit CutFlowItemDelegate(CutFlowPanel *panel, QObject *parent = nullptr)
        : QStyledItemDelegate(parent), panel(panel)
    {
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (!(index.flags() & Qt::ItemIsEnabled)) {
            return;
        }

        const int page = index.data(Qt::UserRole).toInt();
        const int railIndex = index.data(Qt::UserRole + 1).toInt();
        const QRect rect = option.rect.adjusted(2, 2, -2, -2);
        const bool current = panel->currentRailIndex() == railIndex;

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const PageOverlayState state = panel->stateForPage(page);
        const CutColors colors = panel->cutColors();

        QColor background = option.palette.base().color().lighter(current ? 125 : 110);
        painter->setPen(Qt::NoPen);
        painter->setBrush(background);
        painter->drawRoundedRect(rect, 3, 3);

        // A page the plan keeps is washed with the in/out colour, so the rail says
        // "kept" at a glance and not only by the thin band on its edge.
        if (state.inRange) {
            QColor wash = colors.inOut;
            wash.setAlphaF(0.20);
            painter->setBrush(wash);
            painter->drawRoundedRect(rect, 3, 3);
        }

        if (current) {
            painter->setPen(QPen(option.palette.text().color(), 2));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(rect, 3, 3);
        }

        // page-edit: the comparison's rail carries a cell for every step, and a
        // step with no page on this side is the classic placeholder: a circle
        // with a cross in it. It still takes the click, because the step is
        // what the other side shows.
        if (page < 0) {
            const int diameter = qMax(16, qMin(rect.width(), rect.height()) * 2 / 5);
            const QRectF circle(QPointF(rect.center()) - QPointF(diameter / 2.0, diameter / 2.0),
                                QSizeF(diameter, diameter));
            QColor ink = option.palette.text().color();
            ink.setAlpha(150);
            painter->setPen(QPen(ink, 2));
            painter->setBrush(Qt::NoBrush);
            painter->drawEllipse(circle);
            const qreal inset = diameter / 4.0;
            painter->drawLine(circle.topLeft() + QPointF(inset, inset), circle.bottomRight() - QPointF(inset, inset));
            painter->drawLine(circle.topRight() + QPointF(-inset, inset), circle.bottomLeft() + QPointF(inset, -inset));
            painter->restore();
            return;
        }

        const QRect iconArea = rect.adjusted(kFlowPadding, kFlowPadding, -kFlowPadding, -20);
        const QIcon icon = index.data(Qt::DecorationRole).value<QIcon>();
        if (!icon.isNull()) {
            const QPixmap pixmap = icon.pixmap(option.decorationSize);
            const QSize size = pixmap.deviceIndependentSize().toSize();
            QRect target(QPoint(), size);
            target.moveCenter(iconArea.center());
            painter->drawPixmap(target.topLeft(), pixmap);
        } else {
            painter->setBrush(option.palette.base().color().lighter(135));
            painter->setPen(Qt::NoPen);
            painter->drawRoundedRect(iconArea.adjusted(4, 4, -4, -4), 2, 2);
            painter->setPen(option.palette.text().color());
            painter->drawText(iconArea, Qt::AlignCenter, QString::number(page + 1));
        }

        // The page number is always readable, even before the thumbnail loads.
        painter->setPen(option.palette.text().color());
        painter->drawText(rect.adjusted(0, 0, 0, -3), Qt::AlignHCenter | Qt::AlignBottom, QString::number(page + 1));

        // The in/out band runs along the left edge of every page in the range, so
        // consecutive thumbnails read as one continuous band.
        if (state.inRange) {
            painter->setPen(Qt::NoPen);
            QColor band = colors.inOut;
            band.setAlpha(210);
            painter->setBrush(band);
            painter->drawRect(QRect(rect.left(), rect.top(), 5, rect.height()));
            QColor border = colors.inOut;
            border.setAlpha(190);
            painter->setPen(QPen(border, 1));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(rect.adjusted(1, 1, -1, -1), 3, 3);
        }

        if (state.removed) {
            painter->setPen(QPen(colors.removal, 2));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(rect.adjusted(1, 1, -1, -1), 3, 3);
            const int diameter = 20;
            const QPoint centre(rect.right() - diameter / 2 - 4, rect.top() + diameter / 2 + 4);
            painter->setPen(Qt::NoPen);
            QColor sign = colors.removal;
            sign.setAlpha(235);
            painter->setBrush(sign);
            painter->drawEllipse(centre, diameter / 2, diameter / 2);
            painter->setPen(QPen(cutContrastColor(sign), 2, Qt::SolidLine, Qt::RoundCap));
            painter->drawLine(QPointF(centre.x() - 5, centre.y()), QPointF(centre.x() + 5, centre.y()));
        }

        if (state.inPoint || state.outPoint) {
            const QString label = state.inPoint && state.outPoint ? CutFlowPanel::tr("IN/OUT") : (state.inPoint ? CutFlowPanel::tr("IN") : CutFlowPanel::tr("OUT"));
            QFont font = painter->font();
            font.setBold(true);
            font.setPixelSize(10);
            painter->setFont(font);
            const QRect badge(rect.left() + 8, rect.top() + 6,
                              painter->fontMetrics().horizontalAdvance(label) + 8,
                              painter->fontMetrics().height() + 2);
            painter->setPen(Qt::NoPen);
            QColor badgeColor = colors.inOut.darker(140);
            badgeColor.setAlpha(235);
            painter->setBrush(badgeColor);
            painter->drawRoundedRect(badge, 2, 2);
            painter->setPen(cutContrastColor(badgeColor));
            painter->drawText(badge, Qt::AlignCenter, label);
        }

        painter->restore();
    }

private:
    CutFlowPanel *panel;
};

} // namespace

CutFlowPanel::CutFlowPanel(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("cutFlowPanel"));
    setAutoFillBackground(true);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *header = new QWidget(this);
    header->setObjectName(QStringLiteral("cutFlowHeader"));
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(8, 6, 6, 6);
    headerLayout->setSpacing(4);
    auto *titleBox = new QVBoxLayout();
    titleBox->setContentsMargins(0, 0, 0, 0);
    titleBox->setSpacing(0);
    titleLabel = new QLabel(tr("Cut"), header);
    titleLabel->setObjectName(QStringLiteral("cutFlowTitle"));
    QFont titleFont = titleLabel->font();
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);
    countsLabel = new QLabel(header);
    countsLabel->setObjectName(QStringLiteral("cutFlowCounts"));
    QFont countsFont = countsLabel->font();
    countsFont.setPixelSize(11);
    countsLabel->setFont(countsFont);
    titleBox->addWidget(titleLabel);
    titleBox->addWidget(countsLabel);
    headerLayout->addLayout(titleBox, 1);

    // The rail is where the reader already is when the plan is made, so it
    // carries the way to see the plan applied: one click leaves cut mode and
    // opens the preview. Without marks there is nothing to preview, so it waits
    // disabled.
    previewButton = new QToolButton(header);
    previewButton->setObjectName(QStringLiteral("cutFlowPreview"));
    previewButton->setText(tr("Preview"));
    previewButton->setAutoRaise(true);
    previewButton->setToolTip(tr("Leave cut mode and show only the pages the plan keeps"));
    previewButton->setEnabled(false);
    // A click on the rail must not cost the reader the page keys: the rail is a
    // toolbar of the mode, not a form to type in.
    previewButton->setFocusPolicy(Qt::NoFocus);
    headerLayout->addWidget(previewButton, 0, Qt::AlignTop);
    connect(previewButton, &QToolButton::clicked, this, &CutFlowPanel::previewRequested);

    gearButton = new QToolButton(header);
    gearButton->setObjectName(QStringLiteral("cutFlowGear"));
    gearButton->setText(QStringLiteral("\u2699"));
    gearButton->setAutoRaise(true);
    gearButton->setFocusPolicy(Qt::NoFocus);
    gearButton->setToolTip(tr("Cut rail settings"));
    gearButton->setPopupMode(QToolButton::InstantPopup);
    headerLayout->addWidget(gearButton, 0, Qt::AlignTop);
    layout->addWidget(header);

    flow = new QListWidget(this);
    flow->setObjectName(QStringLiteral("cutFlowList"));
    flow->setViewMode(QListView::IconMode);
    flow->setFlow(QListView::TopToBottom);
    flow->setWrapping(false);
    flow->setMovement(QListView::Static);
    flow->setResizeMode(QListView::Adjust);
    flow->setItemAlignment(Qt::AlignCenter);
    flow->setSelectionMode(QAbstractItemView::NoSelection);
    flow->setFocusPolicy(Qt::NoFocus);
    flow->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    flow->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    flow->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    flow->setFrameShape(QFrame::NoFrame);
    flow->setSpacing(kItemSpacing);
    flow->setItemDelegate(new CutFlowItemDelegate(this, flow));
    flow->viewport()->installEventFilter(this);
    flow->viewport()->setAutoFillBackground(true);
    layout->addWidget(flow, 1);

    connect(flow, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (stepMode) {
            const int step = item->data(Qt::UserRole + 1).toInt();
            if (step >= 0 && step < steps.size()) {
                centerSlide(step);
                emit stepActivated(step);
            }
            return;
        }
        const int page = item->data(Qt::UserRole).toInt();
        if (page < 0) {
            return;
        }
        if (!browseMode && (QApplication::keyboardModifiers() & Qt::ControlModifier)) {
            emit pageRemovalToggled(page);
            return;
        }
        centerSlide(page);
        emit goToPage(page);
    });

    buildGearMenu();
    updateMetrics();
    updateHeader();
    initTheme(this);
    initCutColors(this);

    // One decode at a time, off the UI thread: the rail asks for a window of
    // cells when the mode opens, and decoding them here kept the window from
    // painting until the burst was over. The pool is the panel's own, so the
    // work never takes a thread from the scanner or the page renderer.
    thumbnailPool.setMaxThreadCount(1);
}

CutFlowPanel::~CutFlowPanel()
{
    // A decode still running must not post its answer into a panel that is
    // coming down: the pool is drained before the widget starts to go away.
    ++thumbnailGeneration;
    thumbnailPool.clear();
    thumbnailPool.waitForDone();
}

void CutFlowPanel::setSettings(QSettings *settings)
{
    store = settings;
    if (store != nullptr) {
        followCurrent = store->value(QStringLiteral("cutFlowFollow"), true).toBool();
    }
    buildGearMenu();
}

void CutFlowPanel::setHistoryState(bool canUndo, bool canRedo)
{
    historyCanUndo = canUndo;
    historyCanRedo = canRedo;
    if (undoAction != nullptr) {
        undoAction->setEnabled(canUndo);
    }
    if (redoAction != nullptr) {
        redoAction->setEnabled(canRedo);
    }
}

void CutFlowPanel::setFollowCurrentPage(bool follow)
{
    followCurrent = follow;
    if (store != nullptr) {
        store->setValue(QStringLiteral("cutFlowFollow"), follow);
    }
    buildGearMenu();
    const int anchor = stepMode ? currentStep : currentPage;
    if (followCurrent && anchor >= 0) {
        centerSlide(anchor);
    }
}

int CutFlowPanel::itemHeight() const
{
    return imageSize.height() + 2 * kFlowPadding + 18;
}

void CutFlowPanel::updateMetrics()
{
    // The rail is as wide as the page flow's thumbnails. A window built before the
    // reader has loaded its configuration (a comparison opened by a test, or one
    // opened very early) falls back to the default size instead of reading through
    // a null store.
    const QSize previous = imageSize;
    imageSize = Configuration::getConfiguration().getSettings() != nullptr
            ? Configuration::getConfiguration().getGotoSlideSize()
            : QSize(126, 200);
    if (previous.isValid() && previous != imageSize) {
        // The icons on screen were decoded at the old size, and one may still be
        // being decoded: the generation drops it, and clearing the set makes the
        // window decode its cells again at the new size.
        ++thumbnailGeneration;
        decodedThumbnails.clear();
        for (int row = 1; row + 1 < flow->count(); ++row) {
            flow->item(row)->setIcon(QIcon());
        }
    }
    flow->setIconSize(imageSize);
    const QSize itemSize(imageSize.width() + 2 * kFlowPadding, itemHeight());
    for (int row = 1; row + 1 < flow->count(); ++row) {
        flow->item(row)->setSizeHint(itemSize);
    }
    // The rail is as wide as the page flow's thumbnails plus the mark gutter.
    setFixedWidth(imageSize.width() + 2 * kFlowPadding + kMarkGutter);
    updateEdgeSpacing();
}

void CutFlowPanel::updateEdgeSpacing()
{
    if (flow->count() < 2) {
        return;
    }
    // A vertical strip starts at the top: the page flow's full-viewport edge
    // spacers exist to center the first cover of a horizontal carousel, and here
    // they would leave half the rail empty above the first page.
    const QSize edgeSize(imageSize.width() + 2 * kFlowPadding, kFlowPadding);
    flow->item(0)->setSizeHint(edgeSize);
    flow->item(flow->count() - 1)->setSizeHint(edgeSize);
}

void CutFlowPanel::setNumSlides(int slides)
{
    // A new book: whatever is decoding belongs to the old one.
    ++thumbnailGeneration;
    clearThumbnailQueue();
    decodedThumbnails.clear();
    requestedThumbnails.clear();
    flow->clear();
    images.clear();
    images.resize(qMax(0, slides));
    currentPage = -1;
    currentStep = -1;
    stepMode = false;
    steps.clear();
    stepForPage.clear();

    auto *leading = new QListWidgetItem(flow);
    leading->setFlags(Qt::NoItemFlags);
    for (int page = 0; page < slides; ++page) {
        auto *item = new QListWidgetItem(flow);
        item->setData(Qt::UserRole, page);
        item->setData(Qt::UserRole + 1, page);
        item->setToolTip(QString::number(page + 1));
    }
    auto *trailing = new QListWidgetItem(flow);
    trailing->setFlags(Qt::NoItemFlags);

    updateMetrics();
    updateHeader();
}

void CutFlowPanel::setRailSteps(const QVector<RailStep> &railSteps)
{
    // Two new rails: whatever is decoding belongs to the old walk.
    ++thumbnailGeneration;
    clearThumbnailQueue();
    decodedThumbnails.clear();
    requestedThumbnails.clear();
    flow->clear();
    images.clear();
    images.resize(railSteps.size());
    currentPage = -1;
    currentStep = -1;
    stepMode = true;
    steps = railSteps;
    stepForPage.clear();
    for (int step = 0; step < steps.size(); ++step) {
        if (steps.at(step).page >= 0) {
            stepForPage.insert(steps.at(step).page, step);
        }
    }

    auto *leading = new QListWidgetItem(flow);
    leading->setFlags(Qt::NoItemFlags);
    for (int step = 0; step < steps.size(); ++step) {
        const RailStep &railStep = steps.at(step);
        auto *item = new QListWidgetItem(flow);
        item->setData(Qt::UserRole, railStep.page);
        item->setData(Qt::UserRole + 1, step);
        if (railStep.page >= 0) {
            item->setToolTip(tr("Page %1").arg(railStep.page + 1));
        } else {
            item->setToolTip(railStep.extra ? tr("Only in the copy") : tr("Missing from the copy"));
        }
    }
    auto *trailing = new QListWidgetItem(flow);
    trailing->setFlags(Qt::NoItemFlags);

    updateMetrics();
    updateHeader();
}

void CutFlowPanel::setImageReadyForPage(int page, const QByteArray &image)
{
    const int step = stepForPage.value(page, -1);
    if (step < 0 || step >= images.size()) {
        return;
    }
    requestedThumbnails.remove(step);
    images[step] = image;
    if (isVisible() && step >= thumbnailFirst && step <= thumbnailLast) {
        enqueueThumbnail(step);
    }
}

void CutFlowPanel::setCurrentStep(int step)
{
    if (!stepMode || step < 0 || step >= steps.size()) {
        return;
    }
    if (followCurrent || currentStep < 0) {
        centerSlide(step);
        return;
    }
    currentStep = step;
    updateThumbnailWindow();
    flow->viewport()->update();
}

RailStep CutFlowPanel::railStep(int index) const
{
    if (index < 0 || index >= steps.size()) {
        return RailStep();
    }
    return steps.at(index);
}

QIcon CutFlowPanel::railIcon(int page) const
{
    int index = -1;
    if (stepMode) {
        index = stepForPage.value(page, -1);
    } else if (page >= 0 && page < images.size()) {
        index = page;
    }
    if (index < 0 || index + 1 >= flow->count()) {
        return QIcon();
    }
    return flow->item(index + 1)->icon();
}

void CutFlowPanel::setImageReady(int index, const QByteArray &image)
{
    if (index < 0 || index >= images.size()) {
        return;
    }
    requestedThumbnails.remove(index);
    images[index] = image;
    if (isVisible() && index >= thumbnailFirst && index <= thumbnailLast) {
        enqueueThumbnail(index);
    }
}

void CutFlowPanel::clearThumbnailRequest(int index)
{
    requestedThumbnails.remove(index);
}

void CutFlowPanel::setBrowseMode(bool browse)
{
    browseMode = browse;
    if (gearButton != nullptr) {
        gearButton->setVisible(!browseMode);
    }
    if (previewButton != nullptr) {
        previewButton->setVisible(!browseMode);
    }
    updateHeader();
}

void CutFlowPanel::setTitleText(const QString &title)
{
    browseTitle = title;
    updateHeader();
}

void CutFlowPanel::setRetainImages(bool retain)
{
    retainImages = retain;
    if (!retain) {
        requestedThumbnails.clear();
        updateThumbnailWindow();
    }
}

void CutFlowPanel::setCurrentPage(int page)
{
    if (stepMode) {
        return;
    }
    if (page < 0 || page >= images.size()) {
        return;
    }
    if (followCurrent || currentPage < 0) {
        centerSlide(page);
        return;
    }
    currentPage = page;
    updateThumbnailWindow();
    flow->viewport()->update();
}

void CutFlowPanel::scrollToPage(int page)
{
    if (stepMode) {
        if (page < 0 || page >= steps.size()) {
            return;
        }
        centerSlide(page);
        emit visibleStepChanged(page);
        return;
    }
    if (page < 0 || page >= images.size()) {
        return;
    }
    centerSlide(page);
    emit visiblePageChanged(page);
}

void CutFlowPanel::centerSlide(int page)
{
    if (page < 0 || page >= images.size()) {
        return;
    }
    if (stepMode) {
        currentStep = page;
    } else {
        currentPage = page;
    }
    flow->scrollToItem(flow->item(page + 1), QAbstractItemView::PositionAtCenter);
    updateThumbnailWindow();
    flow->viewport()->update();
}

void CutFlowPanel::setPlan(const Segments &segments, const QSet<int> &removed, const QString &path, int totalPages)
{
    states.clear();
    const QList<Range> ranges = segments.ranges(path);
    // Counted from the ranges, not from the painted runs: two ranges that touch
    // are still two ranges to the reader who set them.
    closedRangeCount = 0;
    openRangeCount = 0;
    for (const Range &range : ranges) {
        if (range.closed()) {
            ++closedRangeCount;
        } else {
            ++openRangeCount;
        }
    }
    for (int page = 0; page < totalPages; ++page) {
        PageOverlayState state;
        state.removed = removed.contains(page);
        for (const Range &range : ranges) {
            if (!range.closed()) {
                state.inPoint = range.first == page;
                continue;
            }
            if (page >= range.first && page <= range.last) {
                state.inRange = true;
                state.inPoint = range.first == page;
                state.outPoint = range.last == page;
            }
        }
        if (state.inRange || state.removed || state.inPoint || state.outPoint) {
            states.insert(page, state);
        }
    }
    if (previewButton != nullptr) {
        // A plan with nothing in it has nothing to preview; the button says so
        // by waiting disabled instead of leaving cut mode for an empty view.
        previewButton->setEnabled(!removed.isEmpty() || !ranges.isEmpty());
    }
    updateHeader();
    flow->viewport()->update();
}

PageOverlayState CutFlowPanel::stateForPage(int page) const
{
    return states.value(page);
}

void CutFlowPanel::updateHeader()
{
    if (countsLabel == nullptr) {
        return;
    }
    if (browseMode) {
        titleLabel->setText(browseTitle);
        countsLabel->setText(tr("%1 pages").arg(images.size()));
        return;
    }
    int removed = 0;
    for (auto it = states.cbegin(); it != states.cend(); ++it) {
        if (it->removed) {
            ++removed;
        }
    }
    countsLabel->setText(tr("IO %1 · Del %2").arg(closedRangeCount + openRangeCount).arg(removed));
}

void CutFlowPanel::refreshConfig()
{
    // The rail is as wide as the page flow's thumbnails; that setting can change
    // while the mode is open.
    updateMetrics();
    updateEdgeSpacing();
    updateThumbnailWindow();
}

void CutFlowPanel::updateThumbnailWindow()
{
    const int anchor = stepMode ? currentStep : currentPage;
    if (!isVisible() || anchor < 0 || images.isEmpty()) {
        return;
    }

    const int step = itemHeight() + kItemSpacing;
    const int visiblePages = qMax(1, flow->viewport()->height() / qMax(1, step));
    thumbnailFirst = qMax(0, anchor - visiblePages / 2 - kPrefetchPages);
    thumbnailLast = qMin(images.size() - 1, anchor + (visiblePages - 1) / 2 + kPrefetchPages);

    for (auto it = decodedThumbnails.begin(); it != decodedThumbnails.end();) {
        if (*it < thumbnailFirst || *it > thumbnailLast) {
            flow->item(*it + 1)->setIcon(QIcon());
            it = decodedThumbnails.erase(it);
        } else {
            ++it;
        }
    }

    thumbnailQueue.clear();
    queuedThumbnails.clear();
    const int farthest = qMax(anchor - thumbnailFirst, thumbnailLast - anchor);
    for (int distance = 0; distance <= farthest; ++distance) {
        enqueueThumbnail(anchor - distance);
        if (distance != 0) {
            enqueueThumbnail(anchor + distance);
        }
    }

    if (!retainImages) {
        // The comparison owns no copy of the pages: the bytes of a page far from
        // the window go, and the page is asked for again if it comes back.
        for (int index = 0; index < images.size(); ++index) {
            if ((index < thumbnailFirst || index > thumbnailLast) && !images.at(index).isEmpty()) {
                images[index] = QByteArray();
                requestedThumbnails.remove(index);
            }
        }
    }
    // Cut mode keeps the bytes it already has, but a rail scrolled past the
    // window it was filled for has none: ask for those cells too, so the
    // thumbnail exists wherever the reader scrolls.
    for (int index = thumbnailFirst; index <= thumbnailLast; ++index) {
        if (index < 0 || index >= images.size() || !images.at(index).isEmpty() || requestedThumbnails.contains(index)) {
            continue;
        }
        if (stepMode) {
            const int page = steps.at(index).page;
            if (page < 0) {
                continue;
            }
            requestedThumbnails.insert(index);
            emit pageThumbnailNeeded(page);
        } else {
            requestedThumbnails.insert(index);
            emit pageThumbnailNeeded(index);
        }
    }
}

void CutFlowPanel::enqueueThumbnail(int index)
{
    if (index < thumbnailFirst || index > thumbnailLast || index < 0 || index >= images.size() || images[index].isEmpty() || decodedThumbnails.contains(index) || queuedThumbnails.contains(index)) {
        return;
    }
    if (stepMode && steps.at(index).page < 0) {
        return;
    }
    thumbnailQueue.enqueue(index);
    queuedThumbnails.insert(index);
    pumpThumbnailQueue();
}

void CutFlowPanel::pumpThumbnailQueue()
{
    if (decodeInFlight) {
        return;
    }
    if (!isVisible()) {
        clearThumbnailQueue();
        return;
    }

    while (!thumbnailQueue.isEmpty()) {
        const int index = thumbnailQueue.dequeue();
        queuedThumbnails.remove(index);
        if (index < thumbnailFirst || index > thumbnailLast) {
            continue;
        }
        if (index < 0 || index >= images.size() || images.at(index).isEmpty() || decodedThumbnails.contains(index)) {
            continue;
        }
        if (stepMode && steps.at(index).page < 0) {
            continue;
        }
        decodeInFlight = true;
        // The bytes are shared, not copied: the task only reads the page it was
        // handed, and the cell it belongs to is decided again when the answer
        // comes back, on the UI thread.
        const QByteArray bytes = images.at(index);
        const QSize target = imageSize;
        const quint64 generation = thumbnailGeneration;
        thumbnailPool.start(QRunnable::create([this, index, target, generation, bytes] {
            QBuffer buffer;
            buffer.setData(bytes);
            QImage image;
            if (buffer.open(QIODevice::ReadOnly)) {
                QImageReader reader(&buffer);
                reader.setDecideFormatFromContent(true);
                const QSize sourceSize = reader.size();
                if (sourceSize.isValid()) {
                    reader.setScaledSize(sourceSize.scaled(target, Qt::KeepAspectRatio));
                }
                image = reader.read();
            }
            QMetaObject::invokeMethod(
                    this,
                    [this, index, generation, image] { applyThumbnail(index, generation, image); },
                    Qt::QueuedConnection);
        }));
        return;
    }
}

void CutFlowPanel::applyThumbnail(int index, quint64 generation, const QImage &image)
{
    decodeInFlight = false;
    if (generation == thumbnailGeneration && !image.isNull() && index >= 0 && index < images.size() && index + 1 < flow->count() && index >= thumbnailFirst && index <= thumbnailLast && !decodedThumbnails.contains(index)) {
        flow->item(index + 1)->setIcon(QPixmap::fromImage(image));
        decodedThumbnails.insert(index);
    }
    pumpThumbnailQueue();
}

void CutFlowPanel::clearThumbnailQueue()
{
    thumbnailQueue.clear();
    queuedThumbnails.clear();
    thumbnailFirst = -1;
    thumbnailLast = -1;
}

void CutFlowPanel::buildGearMenu()
{
    if (gearButton->menu() != nullptr) {
        gearButton->menu()->deleteLater();
    }
    auto *menu = new QMenu(gearButton);
    auto *undo = menu->addAction(tr("Undo"));
    undo->setObjectName(QStringLiteral("cutFlowUndo"));
    undo->setEnabled(historyCanUndo);
    connect(undo, &QAction::triggered, this, &CutFlowPanel::undoRequested);
    auto *redo = menu->addAction(tr("Redo"));
    redo->setObjectName(QStringLiteral("cutFlowRedo"));
    redo->setEnabled(historyCanRedo);
    connect(redo, &QAction::triggered, this, &CutFlowPanel::redoRequested);
    undoAction = undo;
    redoAction = redo;
    menu->addSeparator();
    auto *follow = menu->addAction(tr("Follow the reading page"));
    follow->setCheckable(true);
    follow->setChecked(followCurrent);
    connect(follow, &QAction::toggled, this, &CutFlowPanel::setFollowCurrentPage);
    menu->addSeparator();
    auto *colors = menu->addAction(tr("Cut mode colors..."));
    colors->setObjectName(QStringLiteral("cutFlowColors"));
    connect(colors, &QAction::triggered, this, &CutFlowPanel::colorsRequested);
    auto *settings = menu->addAction(tr("Page flow settings..."));
    connect(settings, &QAction::triggered, this, &CutFlowPanel::settingsRequested);
    auto *clear = menu->addAction(tr("Clear all cut marks"));
    connect(clear, &QAction::triggered, this, &CutFlowPanel::clearRequested);
    gearButton->setMenu(menu);
}

void CutFlowPanel::applyCutColors(const CutColors &colors)
{
    this->colors = colors;
    // The delegate reads the two colours from the panel on every paint.
    if (flow != nullptr) {
        flow->viewport()->update();
    }
}

void CutFlowPanel::applyTheme(const Theme &theme)
{
    const QColor background = theme.goToFlowWidget.flowBackgroundColor;
    const QColor text = theme.goToFlowWidget.flowTextColor;

    QPalette palette = this->palette();
    palette.setColor(QPalette::Window, background);
    palette.setColor(QPalette::WindowText, text);
    // the gear and the buttons of a row draw their text with the button roles, which the
    // application palette would otherwise keep from the previous theme
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::Text, text);
    setPalette(palette);

    QPalette flowPalette = flow->palette();
    flowPalette.setColor(QPalette::Base, background);
    flowPalette.setColor(QPalette::Window, background);
    flowPalette.setColor(QPalette::Text, text);
    flow->setPalette(flowPalette);
    flow->viewport()->setPalette(flowPalette);

    QPalette labelPalette = titleLabel->palette();
    labelPalette.setColor(QPalette::WindowText, text);
    titleLabel->setPalette(labelPalette);
    countsLabel->setPalette(labelPalette);

    for (QToolButton *button : findChildren<QToolButton *>()) {
        button->setPalette(palette);
    }
}

bool CutFlowPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == flow->viewport() && event->type() == QEvent::Wheel) {
        auto *wheelEvent = static_cast<QWheelEvent *>(event);
        const QPoint delta = wheelEvent->angleDelta().isNull() ? wheelEvent->pixelDelta() : wheelEvent->angleDelta();
        const int dominant = qAbs(delta.y()) >= qAbs(delta.x()) ? delta.y() : delta.x();
        wheelAccumulator -= dominant;
        const int threshold = wheelEvent->angleDelta().isNull() ? 40 : 120;
        if (qAbs(wheelAccumulator) >= threshold) {
            const int step = wheelAccumulator > 0 ? 1 : -1;
            wheelAccumulator = 0;
            if (stepMode && currentStep >= 0 && !steps.isEmpty()) {
                const int target = qBound(0, currentStep + step, steps.size() - 1);
                if (target != currentStep) {
                    centerSlide(target);
                    emit visibleStepChanged(target);
                }
            } else if (currentPage >= 0 && !images.isEmpty()) {
                const int target = qBound(0, currentPage + step, images.size() - 1);
                if (target != currentPage) {
                    centerSlide(target);
                    emit visiblePageChanged(target);
                }
            }
        }
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void CutFlowPanel::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateEdgeSpacing();
    updateThumbnailWindow();
}

void CutFlowPanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    updateEdgeSpacing();
    const int anchor = stepMode ? currentStep : currentPage;
    if (anchor >= 0) {
        centerSlide(anchor);
    }
    updateThumbnailWindow();
}

} // namespace PageEdit
} // namespace YACReader
