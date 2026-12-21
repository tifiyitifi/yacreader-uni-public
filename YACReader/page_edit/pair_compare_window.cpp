#include "pair_compare_window.h"

#include "cut_flow_panel.h"
#include "pair_page_reader.h"
#include "pair_page_view.h"

#include <QCloseEvent>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSplitter>
#include <QThread>
#include <QVBoxLayout>
#include <QtConcurrent>

namespace YACReader {
namespace PageEdit {
namespace {

// Below this share of pages found in the copy, the window says out loud that the
// two files do not look like the same book. A save keeps most of its pages; a
// different comic keeps none.
constexpr int kUnrelatedPercent = 10;

} // namespace

PairCompareWindow::PairCompareWindow(QWidget *parent)
    : QWidget(parent, Qt::Window)
{
    setObjectName(QStringLiteral("pairCompareWindow"));
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Compare the copy with the original"));
    setFocusPolicy(Qt::StrongFocus);
    resize(1400, 900);

    buildUi();
    initTheme(this);

    thread = new QThread(this);
    reader = new PairPageReader();
    reader->moveToThread(thread);
    connect(thread, &QThread::finished, reader, &QObject::deleteLater);
    connect(reader, &PairPageReader::opened, this, &PairCompareWindow::onOpened);
    connect(reader, &PairPageReader::pageReady, this, &PairCompareWindow::onPageReady);
    connect(reader, &PairPageReader::pageImageReady, this, &PairCompareWindow::onPageImageReady);
    connect(reader, &PairPageReader::pageFailed, this, &PairCompareWindow::onPageFailed);
    thread->start();
}

PairCompareWindow::~PairCompareWindow()
{
    shutdown();
}

void PairCompareWindow::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 8);
    root->setSpacing(8);

    // The "this is not the same book" warning, above everything, because it
    // changes what the rest means.
    banner = new QLabel(this);
    banner->setObjectName(QStringLiteral("pairCompareBanner"));
    banner->setWordWrap(true);
    banner->hide();
    root->addWidget(banner);

    splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setObjectName(QStringLiteral("pairCompareSplitter"));
    splitter->setChildrenCollapsible(false);
    panes[0] = createPane(splitter, 0);
    panes[1] = createPane(splitter, 1);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);
    root->addWidget(splitter, 1);

    // The whole comparison, not only the pair on screen: how many pages match,
    // how many only look like the same place, and how many the copy lacks. The
    // two buttons are the way to the first of each without walking the rest.
    auto *verifyBar = new QWidget(this);
    auto *verifyLayout = new QHBoxLayout(verifyBar);
    verifyLayout->setContentsMargins(2, 0, 2, 0);
    verifyLayout->setSpacing(10);

    verifySummary = new QLabel(verifyBar);
    verifySummary->setObjectName(QStringLiteral("pairVerifySummary"));
    verifySummary->setWordWrap(true);
    verifyLayout->addWidget(verifySummary, 1);

    firstDifferentButton = new QPushButton(tr("First difference"), verifyBar);
    firstDifferentButton->setObjectName(QStringLiteral("pairVerifyFirstDifferent"));
    firstDifferentButton->setEnabled(false);
    verifyLayout->addWidget(firstDifferentButton);

    firstMissingButton = new QPushButton(tr("First missing page"), verifyBar);
    firstMissingButton->setObjectName(QStringLiteral("pairVerifyFirstMissing"));
    firstMissingButton->setEnabled(false);
    verifyLayout->addWidget(firstMissingButton);

    root->addWidget(verifyBar);

    connect(firstDifferentButton, &QPushButton::clicked, this, [this] {
        if (firstDifferentStep >= 0)
            goToStep(firstDifferentStep);
    });
    connect(firstMissingButton, &QPushButton::clicked, this, [this] {
        if (firstMissingStep >= 0)
            goToStep(firstMissingStep);
    });

    auto *footer = new QWidget(this);
    auto *footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(2, 0, 2, 0);
    footerLayout->setSpacing(10);

    stepLabel = new QLabel(footer);
    stepLabel->setObjectName(QStringLiteral("pairCompareStep"));
    footerLayout->addWidget(stepLabel);

    verdictLabel = new QLabel(footer);
    verdictLabel->setObjectName(QStringLiteral("pairCompareVerdict"));
    verdictLabel->setWordWrap(true);
    footerLayout->addWidget(verdictLabel, 1);

    auto *hint = new QLabel(tr("← → turn a pair · Home / End · Esc closes"), footer);
    hint->setObjectName(QStringLiteral("pairCompareHint"));
    hint->setEnabled(false);
    footerLayout->addWidget(hint);
    root->addWidget(footer);
}

PairCompareWindow::Pane PairCompareWindow::createPane(QSplitter *splitter, int side)
{
    auto *container = new QWidget(splitter);
    auto *layout = new QHBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    auto *rail = new CutFlowPanel(container);
    rail->setObjectName(side == 0 ? QStringLiteral("pairRailLeft") : QStringLiteral("pairRailRight"));
    // The comparison only shows pages: no cut marks, no settings, and the pages
    // far from the window are released instead of being kept forever.
    rail->setBrowseMode(true);
    rail->setRetainImages(false);
    // Both rails follow the pair on screen: the page selected on one side has to
    // bring the other side to the same step, not leave it where it was.
    rail->setFollowCurrentPage(true);
    auto *view = new PairPageView(container);
    view->setObjectName(side == 0 ? QStringLiteral("pairPageViewLeft") : QStringLiteral("pairPageViewRight"));

    layout->addWidget(rail);
    layout->addWidget(view, 1);
    splitter->addWidget(container);

    // Both rails are aligned by step: a cell is a pair of the walk, and the side
    // without a page there shows a placeholder instead of losing the cell.
    connect(rail, &CutFlowPanel::stepActivated, this, [this](int step) {
        goToStep(step);
    });
    // Scrolling the rail is the same request as clicking it: both sides move to
    // the pair that holds the new step. A missing cell is a step like any other,
    // so the placeholder of the side that lacks the page is what the window shows.
    connect(rail, &CutFlowPanel::visibleStepChanged, this, [this](int step) {
        goToStep(step);
    });
    connect(rail, &CutFlowPanel::pageThumbnailNeeded, this, [this, side](int page) {
        requestThumbnail(side, page);
    });

    Pane pane;
    pane.rail = rail;
    pane.view = view;
    return pane;
}

void PairCompareWindow::compare(const QString &leftPath, const QString &rightPath, int leftPage)
{
    leftFile = QFileInfo(leftPath).absoluteFilePath();
    rightFile = QFileInfo(rightPath).absoluteFilePath();
    startPage = leftPage;

    resetComparison();
    setWindowTitle(tr("Compare %1 with %2").arg(QFileInfo(leftFile).fileName(), QFileInfo(rightFile).fileName()));
    railOf(0)->setTitleText(QFileInfo(leftFile).fileName());
    railOf(1)->setTitleText(QFileInfo(rightFile).fileName());
    viewOf(0)->setEmpty(tr("Reading the pages..."));
    viewOf(1)->setEmpty(tr("Reading the pages..."));

    show();
    raise();
    activateWindow();
    setFocus();

    const int current = token;
    QMetaObject::invokeMethod(
            reader, [reader = this->reader, leftFile = this->leftFile, rightFile = this->rightFile, current] {
                reader->open(leftFile, rightFile, current);
            },
            Qt::QueuedConnection);
}

void PairCompareWindow::resetComparison()
{
    ++token;
    cancelVerification();
    step = -1;
    alignment = PairAlignment();
    missingPages = 0;
    extraPages = 0;
    firstMissingStep = -1;
    firstDifferentStep = -1;
    if (verifySummary != nullptr)
        verifySummary->clear();
    if (firstDifferentButton != nullptr)
        firstDifferentButton->setEnabled(false);
    if (firstMissingButton != nullptr)
        firstMissingButton->setEnabled(false);
    for (int side = 0; side < 2; ++side) {
        desired[side] = -1;
        requested[side] = -1;
        shown[side] = -1;
        pageImage[side] = QImage();
        pageBytes[side].clear();
        railOf(side)->setNumSlides(0);
        viewOf(side)->setEmpty(QString());
    }
    banner->hide();
    stepLabel->clear();
    verdictLabel->clear();
    verdictLabel->setStyleSheet(QString());
}

void PairCompareWindow::onOpened(int token, const QStringList &leftNames, const QStringList &rightNames, const QString &error)
{
    if (token != this->token) {
        return;
    }

    if (!error.isEmpty()) {
        viewOf(0)->setFailure(error);
        viewOf(1)->setFailure(QString());
        stepLabel->setText(tr("Nothing to compare"));
        return;
    }

    alignment = PairAlignment::align(leftNames, rightNames);

    if (alignment.isEmpty()) {
        viewOf(0)->setEmpty(tr("These files have no pages."));
        viewOf(1)->setEmpty(QString());
        stepLabel->setText(tr("Nothing to compare"));
        return;
    }

    // One cell per step on both rails, in the same order: a page the copy lacks
    // keeps its place in the left column, and a page only the copy has keeps its
    // place in the right one. The cells on the other side say so with a
    // placeholder, so the two columns can be read as one walk.
    QVector<RailStep> leftRail;
    QVector<RailStep> rightRail;
    leftRail.reserve(alignment.stepCount());
    rightRail.reserve(alignment.stepCount());
    for (int i = 0; i < alignment.stepCount(); ++i) {
        const PairStep &pair = alignment.step(i);
        leftRail.append({ pair.left, pair.left < 0 });
        rightRail.append({ pair.right, false });
    }
    railOf(0)->setRailSteps(leftRail);
    railOf(1)->setRailSteps(rightRail);

    updateBanner();

    // The whole comparison: the pages of the original that found no counterpart,
    // the pages the copy only has, and the pairs whose bytes can be checked. The
    // missing count is what the first "missing" button jumps to; the bytes are
    // walked on a worker so a long pair does not freeze the window.
    missingPages = alignment.leftPages() - alignment.pairedSteps();
    extraPages = alignment.rightPages() - alignment.pairedSteps();
    firstMissingStep = -1;
    for (int i = 0; i < alignment.stepCount(); ++i) {
        const PairStep &pair = alignment.step(i);
        if (pair.left >= 0 && pair.right < 0) {
            firstMissingStep = i;
            break;
        }
    }

    QVector<PairVerifyEntry> pairs;
    pairs.reserve(alignment.pairedSteps());
    for (int i = 0; i < alignment.stepCount(); ++i) {
        const PairStep &pair = alignment.step(i);
        if (pair.left >= 0 && pair.right >= 0)
            pairs.append({ i, pair.left, pair.right });
    }
    startVerification(pairs);

    // The pair that holds the page the reader was on, so the window opens on the
    // same picture the reader is looking at.
    int first = alignment.stepForLeftPage(startPage);
    if (first < 0) {
        first = 0;
    }
    step = -1;
    goToStep(first);
}

void PairCompareWindow::onPageReady(int token, int side, int page, const QByteArray &bytes)
{
    if (token != this->token || side < 0 || side > 1) {
        return;
    }
    // The rail takes whatever page arrives; the full page uses the bytes to tell
    // whether the pair is the same content or only the same place.
    railOf(side)->setImageReadyForPage(page, bytes);
    if (page == desired[side]) {
        pageBytes[side] = bytes;
        updateVerdict();
    }
}

void PairCompareWindow::onPageImageReady(int token, int side, int page, const QImage &image)
{
    if (token != this->token || side < 0 || side > 1) {
        return;
    }

    if (requested[side] == page) {
        requested[side] = -1;
    }
    if (page != desired[side]) {
        pump();
        return;
    }

    if (image.isNull()) {
        shown[side] = -1;
        viewOf(side)->setFailure(tr("This page could not be read."));
    } else {
        shown[side] = page;
        pageImage[side] = image;
        viewOf(side)->setPage(image);
    }
    updateVerdict();
    pump();
}

void PairCompareWindow::onPageFailed(int token, int side, int page)
{
    if (token != this->token || side < 0 || side > 1) {
        return;
    }
    if (requested[side] == page) {
        requested[side] = -1;
    }
    if (page == desired[side]) {
        shown[side] = -1;
        viewOf(side)->setFailure(tr("This page could not be read."));
    }
    pump();
}

void PairCompareWindow::goToStep(int target)
{
    if (alignment.isEmpty()) {
        return;
    }
    target = qBound(0, target, alignment.stepCount() - 1);
    if (target == step) {
        return;
    }

    step = target;
    pageBytes[0].clear();
    pageBytes[1].clear();
    updateViews();
    updateStepLabel();
    updateVerdict();
}

void PairCompareWindow::stepBy(int delta)
{
    if (alignment.isEmpty()) {
        return;
    }
    goToStep(step + delta);
}

void PairCompareWindow::updateViews()
{
    if (step < 0 || step >= alignment.stepCount()) {
        return;
    }
    const PairStep &pair = alignment.step(step);

    // The full pages first: the rails ask for their thumbnails when they are told
    // which page to show, and those reads would otherwise queue ahead of the page
    // the reader is waiting for.
    desired[0] = pair.left;
    desired[1] = pair.right;
    pump();

    for (int side = 0; side < 2; ++side) {
        const int page = desired[side];
        // The rail is aligned by step, so it moves even when this side has no
        // page: the placeholder has a cell and the pair keeps its place.
        railOf(side)->setCurrentStep(step);
        if (page >= 0) {
            if (shown[side] == page) {
                // Coming back to a page that is already decoded: show it again,
                // because the placeholder of a missing run may be in its place.
                viewOf(side)->setPage(pageImage[side]);
            } else if (!viewOf(side)->hasPage()) {
                viewOf(side)->setEmpty(tr("Reading page %1...").arg(page + 1));
            }
            continue;
        }

        if (side == 0 && pair.extraCount > 0) {
            viewOf(side)->setExtra(pair.extraCount, pair.extraFirst, pair.extraLast);
        } else if (side == 1 && pair.missingCount > 0) {
            viewOf(side)->setMissing(pair.missingCount, pair.missingFirst, pair.missingLast);
        } else {
            viewOf(side)->setEmpty(QString());
        }
    }
}

void PairCompareWindow::pump()
{
    if (reader == nullptr) {
        return;
    }
    for (int side = 0; side < 2; ++side) {
        const int page = desired[side];
        if (page < 0 || requested[side] >= 0 || shown[side] == page) {
            continue;
        }
        requested[side] = page;
        const int current = token;
        QMetaObject::invokeMethod(
                reader, [reader = this->reader, side, page, current] {
                    reader->readPageForView(side, page, current);
                },
                Qt::QueuedConnection);
    }
}

void PairCompareWindow::requestThumbnail(int side, int page)
{
    if (reader == nullptr || page < 0) {
        return;
    }
    const int current = token;
    QMetaObject::invokeMethod(
            reader, [reader = this->reader, side, page, current] {
                reader->readPage(side, page, current);
            },
            Qt::QueuedConnection);
}

void PairCompareWindow::updateStepLabel()
{
    if (step < 0 || alignment.isEmpty()) {
        return;
    }
    stepLabel->setText(tr("Pair %1 of %2").arg(step + 1).arg(alignment.stepCount()));
}

void PairCompareWindow::updateBanner()
{
    if (alignment.leftPages() > 0 && alignment.matchedPercent() < kUnrelatedPercent) {
        banner->setText(tr("Only %1% of the original was found in the copy. These two files do not look like the "
                           "same book: the comparison will show a page against nothing, then nothing against a "
                           "page, which says nothing about a save.")
                                .arg(alignment.matchedPercent()));
        banner->show();
    } else {
        banner->hide();
    }
}

void PairCompareWindow::updateVerdict()
{
    verdictLabel->setStyleSheet(QString());
    if (step < 0 || step >= alignment.stepCount()) {
        verdictLabel->clear();
        return;
    }

    const PairStep &pair = alignment.step(step);
    if (pair.left < 0 || pair.right < 0) {
        verdictLabel->setText(tr("No counterpart on this side."));
        return;
    }

    if (shown[0] != pair.left || shown[1] != pair.right || pageBytes[0].isEmpty() || pageBytes[1].isEmpty()) {
        verdictLabel->setText(tr("Comparing..."));
        return;
    }

    // The writer copies the bytes of a page, so a copy that is right is identical
    // byte for byte. Anything else is a page that only looks like the same place.
    if (pageBytes[0] == pageBytes[1]) {
        verdictLabel->setText(tr("Identical to the original, byte for byte."));
        verdictLabel->setStyleSheet(QStringLiteral("QLabel { color: #1b7f3a; }"));
    } else {
        verdictLabel->setText(tr("Same place, different content."));
        verdictLabel->setStyleSheet(QStringLiteral("QLabel { color: #b26a00; }"));
    }
}

void PairCompareWindow::startVerification(const QVector<PairVerifyEntry> &pairs)
{
    cancelVerification();
    firstDifferentStep = -1;
    firstDifferentButton->setEnabled(false);
    firstMissingButton->setEnabled(firstMissingStep >= 0);

    if (pairs.isEmpty()) {
        verifySummary->setText(tr("No page of the original has a counterpart, so there is nothing to check."));
        return;
    }

    verifySummary->setText(tr("Checking %1 pairs...").arg(pairs.size()));

    auto cancelled = std::make_shared<std::atomic_bool>(false);
    verifyCancelled = cancelled;
    const int current = token;
    auto *watcher = new QFutureWatcher<PairVerifyResult>(this);
    verifyWatcher = watcher;
    connect(watcher, &QFutureWatcher<PairVerifyResult>::finished, this, [this, watcher, current] {
        const PairVerifyResult result = watcher->result();
        watcher->deleteLater();
        if (verifyWatcher == watcher)
            verifyWatcher = nullptr;
        if (current != token)
            return;
        applyVerification(result);
    });

    // The window can be closed while the walk runs: the guard keeps the progress
    // from reaching a deleted object, and the token keeps it from reaching a
    // comparison that has been replaced.
    QPointer<PairCompareWindow> guard(this);
    watcher->setFuture(QtConcurrent::run([left = leftFile, right = rightFile, pairs, cancelled, guard, current] {
        return verifyPairContent(left, right, pairs, cancelled.get(), [guard, current](int done, int total) {
            if (guard.isNull())
                return;
            QMetaObject::invokeMethod(
                    guard, [guard, current, done, total] {
                        if (guard.isNull() || current != guard->token)
                            return;
                        guard->verifySummary->setText(tr("Checking %1 of %2 pairs...").arg(done).arg(total));
                    },
                    Qt::QueuedConnection);
        });
    }));
}

void PairCompareWindow::applyVerification(const PairVerifyResult &result)
{
    if (!result.error.isEmpty()) {
        verifySummary->setText(result.error);
        firstDifferentButton->setEnabled(false);
        firstMissingButton->setEnabled(firstMissingStep >= 0);
        return;
    }

    if (result.cancelled) {
        verifySummary->setText(tr("The check was stopped."));
        return;
    }

    firstDifferentStep = result.firstDifferentStep;
    firstDifferentButton->setEnabled(firstDifferentStep >= 0);
    firstMissingButton->setEnabled(firstMissingStep >= 0);

    QString text = tr("%1 identical · %2 different · %3 pages missing")
                           .arg(result.identical)
                           .arg(result.different)
                           .arg(missingPages);
    if (extraPages > 0)
        text += tr(" · %1 extra").arg(extraPages);
    verifySummary->setText(text);
}

void PairCompareWindow::cancelVerification()
{
    if (verifyCancelled)
        verifyCancelled->store(true);
}

void PairCompareWindow::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Left:
    case Qt::Key_Up:
    case Qt::Key_PageUp:
    case Qt::Key_Backspace:
        stepBy(-1);
        return;
    case Qt::Key_Right:
    case Qt::Key_Down:
    case Qt::Key_PageDown:
    case Qt::Key_Space:
        stepBy(1);
        return;
    case Qt::Key_Home:
        goToStep(0);
        return;
    case Qt::Key_End:
        goToStep(alignment.stepCount() - 1);
        return;
    case Qt::Key_Escape:
        close();
        return;
    default:
        QWidget::keyPressEvent(event);
    }
}

void PairCompareWindow::closeEvent(QCloseEvent *event)
{
    shutdown();
    emit closed();
    QWidget::closeEvent(event);
}

void PairCompareWindow::shutdown()
{
    cancelVerification();
    if (thread == nullptr) {
        return;
    }
    if (reader != nullptr) {
        QMetaObject::invokeMethod(reader, [reader = this->reader] { reader->close(); }, Qt::BlockingQueuedConnection);
        reader = nullptr;
    }
    thread->quit();
    thread->wait();
    thread = nullptr;
}

void PairCompareWindow::applyTheme(const Theme &theme)
{
    QPalette palette = this->palette();
    palette.setColor(QPalette::Window, theme.viewer.defaultBackgroundColor);
    palette.setColor(QPalette::WindowText, theme.viewer.defaultTextColor);
    // The labels and the buttons inherit this palette: leaving the button roles out keeps
    // their text on the colour of the previous theme.
    palette.setColor(QPalette::Base, theme.viewer.defaultBackgroundColor);
    palette.setColor(QPalette::Text, theme.viewer.defaultTextColor);
    palette.setColor(QPalette::ButtonText, theme.viewer.defaultTextColor);
    setPalette(palette);
    update();
}

} // namespace PageEdit
} // namespace YACReader
