#ifndef OCR_NOTE_PANEL_H
#define OCR_NOTE_PANEL_H

#include <QElapsedTimer>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QWidget>

class QPlainTextEdit;
class QTimer;
class QToolButton;

namespace Ocr {

// The dialogue of a displayed unit the reader turned sideways, written upright
// in a card over the page.
//
// The card is a state of the unit, not a notification: the header says which
// page or slice was read and how it was turned, the body carries the words, and
// the footer shows the recognition progress with an estimate. An answer with no
// words keeps the card and says so, instead of disappearing.
//
// It has two places. By default it is laid out in the gap between the top of the
// page and the top of the view, beside a visible tool window; when that gap is
// shorter than the card it sits below the top edge and covers the page's upper
// edge, which is better than hiding the words. A reader who drags it takes over
// the place; a double click gives it back to the page gap. Esc dismisses it for
// the unit on screen. See `ocr_note_layout.h` for the default rule.
//
// The text comes from Ocr::NoteProvider, which answers through the
// Webtoon::DialogueProvider seam: a turned slice is read from its stored bands,
// anything else from an upright image of the page. Without a provider the panel
// is never shown; it is not a decoration the reader has to close.
class NotePanel : public QWidget
{
    Q_OBJECT
public:
    explicit NotePanel(QWidget *parent = nullptr);

    // The unit the card belongs to, e.g. "Page 130 · slice 1 · turned 90° left".
    // A new unit forgets an Esc dismissal.
    void setUnitTitle(const QString &title);
    QString unitTitle() const { return title; }

    // The words of the unit. An empty list is the "no dialogue" state, not a
    // reason to hide the card.
    void setLines(const QStringList &lines);
    void setEmpty();
    void setMessage(const QString &message);
    // The words as the card shows them now, edits included.
    QString text() const;
    // How many tiles of the unit have been recognized. A single tile shows an
    // indeterminate bar, because it reports nothing until it finishes.
    void setProgress(int done, int total);
    void clear();
    // Puts the card away for the unit on screen. A new unit brings it back.
    void dismiss();

    bool isEmptyState() const { return emptyState; }
    bool isRecognising() const { return recognising; }

    // (-1, -1) puts the panel back under the page-gap rule; any other point is
    // a place the reader chose and is kept, clamped to the view.
    void restorePosition(const QPoint &position);
    // The same place as a fraction of the view, so a window of another size
    // keeps the note where the reader put it. (-1, -1) is the page-gap rule.
    void restorePositionFraction(const QPointF &fraction);
    QPointF positionFraction() const;
    bool hasManualPosition() const { return manualPositionValid; }
    // Places the panel for `pageRect`, in the parent's coordinates. A manual
    // place is kept; the default follows the page and keeps clear of `avoid`.
    void placeAbove(const QRect &pageRect, const QRect &avoid = QRect());

    QSize preferredSize() const;

    // The type sizes and the smallest card, as the design of the card defines
    // them. Public so a test can hold the readable minimum without reading the
    // paint code.
    static int bodyFontPixelSize();
    static int minimumWidth();
    static int minimumHeight();

signals:
    void positionChanged(const QPoint &position);
    void dismissed();
    // The reader asked the unit on screen to be read again. The owner drops
    // what it kept for the unit and asks the recognizer once more.
    void reRecogniseRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    void showCard();
    void refreshSize();
    void layoutChildren();
    void applyManualPlace();
    void clampToParent();
    void updateProgressTimer();
    void updateActionState();
    void restartClockIfNeeded();
    int contentWidth() const;
    QSize cardSize(int cardWidth) const;
    QRect bodyRect() const;
    QRect actionsRect() const;
    QString bodyText() const;
    QString stateText() const;
    QString estimateText() const;
    void setBodyText(const QString &text, bool words);
    void copyText();

    QStringList lines;
    QString message;
    QString title;
    // The words are a real text field so they can be selected, corrected and
    // copied; an answer without words stays a read-only sentence.
    QPlainTextEdit *bodyEdit = nullptr;
    QToolButton *copyButton = nullptr;
    QToolButton *reRecogniseButton = nullptr;
    // An answer with words is on the card (an empty answer or a message is not).
    bool wordsShown = false;
    QPoint manualPosition;
    // The place as a fraction of the view; (-1, -1) means the absolute point
    // above is the one the reader chose.
    QPointF manualFraction = QPointF(-1, -1);
    bool manualPositionValid = false;
    QPoint dragOffset;
    bool dragging = false;
    bool emptyState = false;
    bool recognising = false;
    bool dismissedByReader = false;
    int progressDone = 0;
    int progressTotal = 0;
    bool progressVisible = false;
    int progressPulse = 0;
    QElapsedTimer progressClock;
    QTimer *progressTimer = nullptr;
    QTimer *etaTimer = nullptr;
};

} // namespace Ocr

#endif // OCR_NOTE_PANEL_H
