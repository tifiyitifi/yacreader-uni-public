#include "ocr_note_panel.h"

#include "ocr_note_layout.h"

#include <QClipboard>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPalette>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextOption>
#include <QTimer>
#include <QToolButton>
#include <QtMath>

namespace Ocr {

namespace {
// The card is laid out like a small dialog: a header that names the unit, the
// words, and a footer with the recognition progress. The numbers are the ones
// the feature document fixes: a 15 px body and a 280 px floor are the readable
// minimum on a 100% screen, and 1.55 is the line height CJK text needs.
constexpr int kShadowMargin = 8;
constexpr int kPadding = 16;
constexpr int kRadius = 12;
constexpr int kMinWidth = 280;
constexpr int kMaxWidth = 560;
constexpr int kMinHeight = 96;
constexpr int kBodyPixelSize = 15;
constexpr int kHeaderPixelSize = 12;
constexpr int kFooterPixelSize = 11;
constexpr int kHeaderGap = 8;
constexpr int kFooterGap = 10;
constexpr int kProgressRowHeight = 14;
constexpr int kProgressBarHeight = 3;
constexpr int kActionRowHeight = 22;
constexpr int kActionGap = 8;
constexpr int kParagraphGap = 2;
constexpr int kLineHeightPercent = 155;
// The gap between the page and the card, and the inset from the top of the view
// when the page has no room above. The shadow margin is part of the widget, so
// the card's own edge keeps 16 + 8 px from the page.
constexpr int kPageGap = 8;
constexpr int kTopInset = 4;

const QColor kSurface(24, 24, 27, 235);
const QColor kBorder(255, 255, 255, 36);
const QColor kText(242, 242, 247);
const QColor kMuted(242, 242, 247, 178);
const QColor kAccent(120, 200, 255);

QFont sizedFont(const QFont &base, int pixelSize, QFont::Weight weight = QFont::Normal)
{
    QFont font = base;
    font.setPixelSize(pixelSize);
    font.setWeight(weight);
    return font;
}

QFont bodyFont(const QFont &base)
{
    return sizedFont(base, kBodyPixelSize);
}

void styleDocument(QTextDocument *document, const QFont &font)
{
    document->setDocumentMargin(0);
    document->setDefaultFont(font);
    QTextOption option = document->defaultTextOption();
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    document->setDefaultTextOption(option);
}

// The card's words share one line height and paragraph gap, whether they are
// measured in a throwaway document or typed in the field on screen.
void styleBlocks(QTextDocument *document)
{
    QTextCursor cursor(document);
    cursor.select(QTextCursor::Document);
    QTextBlockFormat format;
    format.setLineHeight(kLineHeightPercent, QTextBlockFormat::ProportionalHeight);
    format.setBottomMargin(kParagraphGap);
    cursor.mergeBlockFormat(format);
}

void buildDocument(QTextDocument *document, const QFont &font, const QString &text, int width)
{
    styleDocument(document, font);
    document->setPlainText(text);
    styleBlocks(document);
    document->setTextWidth(width);
}
} // namespace

NotePanel::NotePanel(QWidget *parent)
    : QWidget(parent)
{
    // The background is painted by hand so the page stays visible through the
    // card, and so the card can keep a soft edge over the drawing.
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::ClickFocus);
    setCursor(Qt::OpenHandCursor);
    setAccessibleName(tr("Dialogue of the turned page"));

    // The words are a real text field, not a painting: the reader can select a
    // line, correct a misread character and copy the result. The card still
    // paints its own ground and header, and the field is transparent over it.
    bodyEdit = new QPlainTextEdit(this);
    bodyEdit->setObjectName(QStringLiteral("ocrNoteText"));
    bodyEdit->setFrameShape(QFrame::NoFrame);
    bodyEdit->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    bodyEdit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    bodyEdit->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    bodyEdit->setFont(bodyFont(font()));
    bodyEdit->setAccessibleName(tr("Dialogue text"));
    bodyEdit->viewport()->setAutoFillBackground(false);
    QPalette editPalette = bodyEdit->palette();
    editPalette.setColor(QPalette::Base, Qt::transparent);
    editPalette.setColor(QPalette::Text, kText);
    editPalette.setColor(QPalette::Highlight, QColor(120, 200, 255, 90));
    editPalette.setColor(QPalette::HighlightedText, kText);
    bodyEdit->setPalette(editPalette);
    styleDocument(bodyEdit->document(), bodyFont(font()));
    bodyEdit->installEventFilter(this);
    connect(bodyEdit, &QPlainTextEdit::textChanged, this, [this] {
        // An edit changes how many lines the card holds: it grows with the
        // words instead of hiding them behind a scroll of a fixed box.
        refreshSize();
        clampToParent();
        updateActionState();
    });

    const QString actionStyle = QStringLiteral(
            "QToolButton { color: rgba(242, 242, 247, 178); border: none; padding: 2px 6px; }"
            "QToolButton:hover { color: rgb(242, 242, 247); }"
            "QToolButton:disabled { color: rgba(242, 242, 247, 70); }");
    copyButton = new QToolButton(this);
    copyButton->setObjectName(QStringLiteral("ocrNoteCopy"));
    copyButton->setText(tr("Copy"));
    copyButton->setToolTip(tr("Copy the dialogue: the selection, or all of it"));
    copyButton->setAutoRaise(true);
    copyButton->setCursor(Qt::PointingHandCursor);
    copyButton->setStyleSheet(actionStyle);
    connect(copyButton, &QToolButton::clicked, this, &NotePanel::copyText);

    reRecogniseButton = new QToolButton(this);
    reRecogniseButton->setObjectName(QStringLiteral("ocrNoteRerecognise"));
    reRecogniseButton->setText(tr("Recognize again"));
    reRecogniseButton->setToolTip(tr("Read this unit again, dropping the answer kept for it"));
    reRecogniseButton->setAutoRaise(true);
    reRecogniseButton->setCursor(Qt::PointingHandCursor);
    reRecogniseButton->setStyleSheet(actionStyle);
    connect(reRecogniseButton, &QToolButton::clicked, this, &NotePanel::reRecogniseRequested);
    updateActionState();

    progressTimer = new QTimer(this);
    progressTimer->setInterval(40);
    connect(progressTimer, &QTimer::timeout, this, [this] {
        progressPulse = (progressPulse + 6) % 120;
        update();
    });

    // The estimate is written in seconds: one repaint a second is enough, and
    // the pulse of an indeterminate bar keeps its own timer.
    etaTimer = new QTimer(this);
    etaTimer->setInterval(1000);
    connect(etaTimer, &QTimer::timeout, this, [this] { update(); });

    hide();
}

int NotePanel::bodyFontPixelSize()
{
    return kBodyPixelSize;
}

int NotePanel::minimumWidth()
{
    return kMinWidth;
}

int NotePanel::minimumHeight()
{
    return kMinHeight;
}

void NotePanel::setUnitTitle(const QString &title)
{
    if (this->title == title) {
        return;
    }
    this->title = title;
    // A dismissal belongs to the unit that was on screen; the next one is read.
    dismissedByReader = false;
    updateActionState();
}

void NotePanel::setLines(const QStringList &lines)
{
    if (lines.isEmpty()) {
        setEmpty();
        return;
    }
    this->lines = lines;
    message.clear();
    emptyState = false;
    recognising = false;
    progressVisible = false;
    setBodyText(lines.join(QLatin1Char('\n')), true);
    updateProgressTimer();
    showCard();
}

void NotePanel::setEmpty()
{
    lines.clear();
    message.clear();
    emptyState = true;
    recognising = false;
    progressVisible = false;
    setBodyText(tr("No dialogue found on this page"), false);
    updateProgressTimer();
    showCard();
}

void NotePanel::setMessage(const QString &message)
{
    this->message = message;
    lines.clear();
    emptyState = false;
    // A message is either "recognising" (the caller sets the progress right
    // after) or a failure; either way the previous bar is not this message's.
    recognising = false;
    progressVisible = false;
    if (message.isEmpty()) {
        setBodyText(QString(), false);
        updateProgressTimer();
        hide();
        return;
    }
    setBodyText(message, false);
    updateProgressTimer();
    showCard();
}

void NotePanel::setProgress(int done, int total)
{
    progressDone = done;
    progressTotal = total;
    progressVisible = true;
    recognising = true;
    progressPulse = 0;
    restartClockIfNeeded();
    updateProgressTimer();
    updateActionState();
    showCard();
}

void NotePanel::clear()
{
    lines.clear();
    message.clear();
    emptyState = false;
    recognising = false;
    progressVisible = false;
    dismissedByReader = false;
    progressDone = 0;
    progressTotal = 0;
    progressClock.invalidate();
    setBodyText(QString(), false);
    updateProgressTimer();
    hide();
}

QString NotePanel::text() const
{
    return bodyEdit != nullptr ? bodyEdit->toPlainText() : QString();
}

void NotePanel::restorePosition(const QPoint &position)
{
    if (parentWidget() == nullptr) {
        return;
    }

    if (position.x() < 0 && position.y() < 0) {
        manualPositionValid = false;
        manualFraction = QPointF(-1, -1);
        return;
    }
    manualPosition = position;
    manualFraction = QPointF(-1, -1);
    manualPositionValid = true;
    move(position);
    clampToParent();
}

void NotePanel::restorePositionFraction(const QPointF &fraction)
{
    if (fraction.x() < 0 || fraction.y() < 0) {
        manualPositionValid = false;
        manualFraction = QPointF(-1, -1);
        return;
    }
    manualFraction = fraction;
    manualPositionValid = true;
    applyManualPlace();
}

QPointF NotePanel::positionFraction() const
{
    if (!manualPositionValid || parentWidget() == nullptr || parentWidget()->width() <= 0 ||
        parentWidget()->height() <= 0) {
        return QPointF(-1, -1);
    }
    if (manualFraction.x() >= 0 && manualFraction.y() >= 0) {
        return manualFraction;
    }
    return QPointF(double(pos().x()) / parentWidget()->width(), double(pos().y()) / parentWidget()->height());
}

void NotePanel::applyManualPlace()
{
    if (parentWidget() == nullptr) {
        return;
    }
    if (manualFraction.x() >= 0 && manualFraction.y() >= 0) {
        // A place kept as a fraction follows the reader's window: the note is
        // sized by its own words, so an absolute point would land elsewhere.
        const QPoint target(qRound(manualFraction.x() * parentWidget()->width()),
                            qRound(manualFraction.y() * parentWidget()->height()));
        move(target);
    } else {
        move(manualPosition);
    }
    clampToParent();
}

void NotePanel::placeAbove(const QRect &pageRect, const QRect &avoid)
{
    if (parentWidget() == nullptr) {
        return;
    }
    refreshSize();

    if (manualPositionValid) {
        applyManualPlace();
        return;
    }

    const QRect placed = Ocr::noteRect(parentWidget()->rect(), pageRect, size(),
                                       kPageGap, kTopInset, avoid);
    if (placed.isEmpty()) {
        return;
    }
    setGeometry(placed);

    // A tool window or a zoomed page can leave the card narrower than the width
    // its words asked for. The words are re-flowed for the width it actually
    // gets, so the height is still the height of what is written.
    const int gotWidth = placed.width() - 2 * kShadowMargin;
    if (gotWidth > 0 && gotWidth < width() - 2 * kShadowMargin) {
        const QRect reflowed = Ocr::noteRect(
                parentWidget()->rect(), pageRect, cardSize(gotWidth), kPageGap, kTopInset, avoid);
        if (!reflowed.isEmpty()) {
            setGeometry(reflowed);
        }
    }
}

void NotePanel::showCard()
{
    if (dismissedByReader) {
        return;
    }
    refreshSize();
    clampToParent();
    show();
    raise();
}

void NotePanel::dismiss()
{
    dismissedByReader = true;
    hide();
    emit dismissed();
}

QString NotePanel::bodyText() const
{
    return text();
}

void NotePanel::setBodyText(const QString &text, bool words)
{
    if (bodyEdit == nullptr) {
        return;
    }
    wordsShown = words;
    const QSignalBlocker blocker(bodyEdit);
    bodyEdit->setPlainText(text);
    styleBlocks(bodyEdit->document());
    bodyEdit->setReadOnly(!words);
    QPalette palette = bodyEdit->palette();
    palette.setColor(QPalette::Text, words ? kText : kMuted);
    bodyEdit->setPalette(palette);
    updateActionState();
}

void NotePanel::copyText()
{
    QString selected = bodyEdit->textCursor().selectedText();
    selected.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
    QGuiApplication::clipboard()->setText(selected.isEmpty() ? bodyEdit->toPlainText() : selected);
}

void NotePanel::updateActionState()
{
    if (copyButton == nullptr || reRecogniseButton == nullptr || bodyEdit == nullptr) {
        return;
    }
    const bool busy = recognising;
    copyButton->setEnabled(!busy && wordsShown && !bodyEdit->toPlainText().isEmpty());
    // A unit that found nothing is worth reading again as much as one that
    // found the wrong thing.
    reRecogniseButton->setEnabled(!busy && !title.isEmpty());
}

QRect NotePanel::bodyRect() const
{
    const QRect card = rect().adjusted(kShadowMargin, kShadowMargin, -kShadowMargin, -kShadowMargin);
    const QFontMetrics headerMetrics(sizedFont(font(), kHeaderPixelSize));
    const int top = card.top() + kPadding + headerMetrics.height() + 1 + kHeaderGap;
    const int bottom = actionsRect().top() - kFooterGap;
    return QRect(card.left() + kPadding, top,
                 qMax(0, card.width() - 2 * kPadding), qMax(0, bottom - top));
}

QRect NotePanel::actionsRect() const
{
    const QRect card = rect().adjusted(kShadowMargin, kShadowMargin, -kShadowMargin, -kShadowMargin);
    // The progress row owns the very bottom while a recognition runs: the
    // actions sit above it and above the bar.
    const int bottom = card.bottom() - kPadding - (progressVisible ? kProgressRowHeight + kFooterGap : 0);
    return QRect(card.left() + kPadding, bottom - kActionRowHeight,
                 qMax(0, card.width() - 2 * kPadding), kActionRowHeight);
}

void NotePanel::layoutChildren()
{
    if (bodyEdit == nullptr || copyButton == nullptr || reRecogniseButton == nullptr) {
        return;
    }
    bodyEdit->setGeometry(bodyRect());

    const QRect actions = actionsRect();
    reRecogniseButton->adjustSize();
    copyButton->adjustSize();
    const int height = qMax(reRecogniseButton->height(), copyButton->height());
    const int y = actions.top() + qMax(0, (actions.height() - height) / 2);
    reRecogniseButton->move(actions.right() - reRecogniseButton->width() + 1, y);
    copyButton->move(reRecogniseButton->x() - kActionGap - copyButton->width(), y);
}

QString NotePanel::stateText() const
{
    if (!recognising) {
        return QString();
    }
    if (progressTotal > 1) {
        return tr("Recognising %1/%2").arg(progressDone).arg(progressTotal);
    }
    return tr("Recognising…");
}

QString NotePanel::estimateText() const
{
    if (!progressVisible || progressTotal <= 1) {
        return QString();
    }
    if (progressDone <= 0 || !progressClock.isValid()) {
        return tr("estimating…");
    }
    if (progressDone >= progressTotal) {
        return QString();
    }
    const double elapsed = double(progressClock.elapsed()) / 1000.0;
    const double remaining = elapsed / progressDone * (progressTotal - progressDone);
    return tr("~%1 s").arg(qMax(1, qRound(remaining)));
}

int NotePanel::contentWidth() const
{
    int available = kMaxWidth - 2 * kPadding;
    if (parentWidget() != nullptr) {
        // Leave the shadow margin and the page gap out of the width the card
        // may use, so the card always fits beside the page edge.
        available = qMin(available, parentWidget()->width() - 2 * (kShadowMargin + kPageGap) - 2 * kPadding);
    }
    available = qMax(80, available);

    const QFontMetrics metrics(bodyFont(font()));
    int natural = 0;
    const QStringList paragraphs = bodyText().split(QLatin1Char('\n'));
    for (const QString &paragraph : paragraphs) {
        natural = qMax(natural, metrics.horizontalAdvance(paragraph));
    }

    // The header names the unit the words came from: at the card's own minimum
    // it must not be cut down to "Page 1 · slice 1 · tur…". The words decide the
    // width only when they are wider than the header.
    const QFontMetrics headerMetrics(sizedFont(font(), kHeaderPixelSize, QFont::DemiBold));
    const QString state = stateText();
    const int stateWidth = state.isEmpty() ? 0 : headerMetrics.horizontalAdvance(state) + 12;
    natural = qMax(natural, headerMetrics.horizontalAdvance(title) + stateWidth);
    return qBound(kMinWidth - 2 * kPadding, natural, available);
}

QSize NotePanel::cardSize(int cardWidth) const
{
    const int contentBox = qMax(80, cardWidth - 2 * kPadding);

    QTextDocument document;
    buildDocument(&document, bodyFont(font()), bodyText(), contentBox);
    const int bodyHeight = qCeil(document.size().height());

    const QFontMetrics headerMetrics(sizedFont(font(), kHeaderPixelSize));
    int cardHeight = kPadding + headerMetrics.height() + kHeaderGap + bodyHeight +
            kFooterGap + kActionRowHeight + kPadding;
    if (progressVisible) {
        cardHeight += kFooterGap + kProgressRowHeight;
    }
    cardHeight = qMax(kMinHeight, cardHeight);
    if (parentWidget() != nullptr) {
        cardHeight = qMin(cardHeight, qMax(kMinHeight, parentWidget()->height() - 2 * (kShadowMargin + kPageGap)));
    }

    return QSize(qMax(80, cardWidth) + 2 * kShadowMargin, cardHeight + 2 * kShadowMargin);
}

QSize NotePanel::preferredSize() const
{
    return cardSize(contentWidth() + 2 * kPadding);
}

void NotePanel::refreshSize()
{
    setFixedSize(preferredSize());
    layoutChildren();
}

void NotePanel::clampToParent()
{
    if (parentWidget() == nullptr) {
        return;
    }
    const QRect area = parentWidget()->rect();
    const int x = qBound(0, pos().x(), qMax(0, area.width() - width()));
    const int y = qBound(0, pos().y(), qMax(0, area.height() - height()));
    move(x, y);
}

void NotePanel::restartClockIfNeeded()
{
    // The clock starts on the first tile count (usually "0 of N"), not on the
    // first tile: an estimate measured from one tile is mostly noise.
    if (!progressClock.isValid() || progressDone <= 0) {
        progressClock.start();
    }
}

void NotePanel::updateProgressTimer()
{
    if (progressVisible && progressTotal <= 1) {
        if (!progressTimer->isActive()) {
            progressTimer->start();
        }
    } else if (progressTimer->isActive()) {
        progressTimer->stop();
    }

    if (progressVisible && progressTotal > 1) {
        if (!etaTimer->isActive()) {
            etaTimer->start();
        }
    } else if (etaTimer->isActive()) {
        etaTimer->stop();
    }
}

void NotePanel::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QRect card = rect().adjusted(kShadowMargin, kShadowMargin, -kShadowMargin, -kShadowMargin);

    // A soft edge made of a few rings, drawn inside the widget: the page stays
    // visible through them and the card reads as raised over the drawing.
    painter.setPen(Qt::NoPen);
    for (int ring = kShadowMargin; ring >= 1; --ring) {
        const int alpha = 10 + (kShadowMargin - ring) * 4;
        painter.setBrush(QColor(0, 0, 0, alpha));
        painter.drawRoundedRect(card.adjusted(-ring, -ring + 1, ring, ring + 1), kRadius + ring, kRadius + ring);
    }

    painter.setBrush(kSurface);
    painter.setPen(QPen(kBorder, 1));
    painter.drawRoundedRect(QRectF(card).adjusted(0.5, 0.5, -0.5, -0.5), kRadius, kRadius);
    painter.setPen(Qt::NoPen);

    const int y = card.top() + kPadding;

    // The header: the unit that was read on the left, what the note is doing on
    // the right.
    const QFont headerFont = sizedFont(font(), kHeaderPixelSize, QFont::DemiBold);
    const QFontMetrics headerMetrics(headerFont);
    const QString state = stateText();
    const int stateWidth = state.isEmpty() ? 0 : headerMetrics.horizontalAdvance(state) + 12;
    const QRect headerRect(card.left() + kPadding, y, card.width() - 2 * kPadding, headerMetrics.height());
    painter.setFont(headerFont);
    painter.setPen(kMuted);
    const QString shownTitle = headerMetrics.elidedText(title, Qt::ElideRight,
                                                        qMax(0, headerRect.width() - stateWidth));
    painter.drawText(QRect(headerRect.left(), headerRect.top(), headerRect.width() - stateWidth, headerRect.height()),
                     Qt::AlignLeft | Qt::AlignVCenter, shownTitle);
    if (!state.isEmpty()) {
        painter.setPen(kAccent);
        painter.drawText(QRect(headerRect.right() - stateWidth + 12, headerRect.top(), stateWidth - 12, headerRect.height()),
                         Qt::AlignRight | Qt::AlignVCenter, state);
    }
    // The words are the child text field, laid out over the card: they are
    // drawn there, not here, so they can be selected and edited.

    if (!progressVisible) {
        return;
    }

    // The footer: the bar, and how much longer the recognition is expected to
    // take. The label is drawn first so the bar can use the room left beside it.
    const QFont estimateFont = sizedFont(font(), kFooterPixelSize);
    const QFontMetrics estimateMetrics(estimateFont);
    const QString estimate = estimateText();
    const int estimateWidth = estimate.isEmpty() ? 0 : estimateMetrics.horizontalAdvance(estimate) + 10;
    const int barY = card.bottom() - kPadding - kProgressBarHeight;
    const QRect bar(card.left() + kPadding, barY,
                    qMax(1, card.width() - 2 * kPadding - estimateWidth), kProgressBarHeight);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 255, 255, 45));
    painter.drawRoundedRect(bar, 1.5, 1.5);

    int filled = 0;
    if (progressTotal > 1) {
        filled = qRound(double(bar.width()) * qBound(0, progressDone, progressTotal) / progressTotal);
        painter.setBrush(kAccent);
        painter.drawRoundedRect(QRect(bar.x(), bar.y(), filled, bar.height()), 1.5, 1.5);
    } else {
        // One indeterminate segment travelling across the groove.
        const int segment = qMax(18, bar.width() / 4);
        const int travel = qMax(1, bar.width() - segment);
        painter.setBrush(QColor(120, 200, 255, 220));
        const int x = bar.x() + (travel * progressPulse) / 120;
        painter.drawRoundedRect(QRect(x, bar.y(), segment, bar.height()), 1.5, 1.5);
    }

    if (!estimate.isEmpty()) {
        painter.setFont(estimateFont);
        painter.setPen(kMuted);
        painter.drawText(QRect(bar.right() + 10, bar.top() - 6, estimateWidth - 10, kProgressRowHeight),
                         Qt::AlignRight | Qt::AlignVCenter, estimate);
    }
}

void NotePanel::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        dismiss();
        event->accept();
        return;
    }
    if (event->matches(QKeySequence::Copy)) {
        copyText();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

bool NotePanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == bodyEdit && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape) {
            dismiss();
            return true;
        }
        // The field's own copy only knows a selection; the card copies all of
        // its words when nothing is selected, the way the card always could.
        if (key->matches(QKeySequence::Copy) && !bodyEdit->textCursor().hasSelection()) {
            copyText();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void NotePanel::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    layoutChildren();
    // A new message can make the note taller: a place kept as a fraction is
    // applied again, so the card grows from the corner the reader chose.
    if (manualPositionValid) {
        applyManualPlace();
    }
}

void NotePanel::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    setFocus(Qt::MouseFocusReason);
    dragging = true;
    dragOffset = event->position().toPoint();
    setCursor(Qt::ClosedHandCursor);
    event->accept();
}

void NotePanel::mouseMoveEvent(QMouseEvent *event)
{
    if (!dragging) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    const QPoint target = mapToParent(event->position().toPoint() - dragOffset);
    move(target);
    clampToParent();
    event->accept();
}

void NotePanel::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || !dragging) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    dragging = false;
    setCursor(Qt::OpenHandCursor);
    manualPosition = pos();
    manualFraction = QPointF(-1, -1);
    manualPositionValid = true;
    emit positionChanged(pos());
    event->accept();
}

void NotePanel::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mouseDoubleClickEvent(event);
        return;
    }
    manualPositionValid = false;
    manualFraction = QPointF(-1, -1);
    emit positionChanged(QPoint(-1, -1));
    event->accept();
}

} // namespace Ocr
