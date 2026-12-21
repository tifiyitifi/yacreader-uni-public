#include "ocr/ocr_note_panel.h"
#include "ocr/ocr_note_provider.h"
#include "webtoon/webtoon_slice_image.h"

#include <QApplication>
#include <QClipboard>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

class FakeRecognizer : public Ocr::Recognizer
{
    Q_OBJECT
public:
    bool available = true;
    int requests = 0;
    int nextId = 1;
    int pendingId = -1;
    QImage lastImage;

    bool isAvailable() const override { return available; }
    QString unavailableReason() const override { return QStringLiteral("no model"); }

    int request(const QImage &image, const Ocr::Options &, const QString &) override
    {
        ++requests;
        lastImage = image;
        pendingId = nextId++;
        return pendingId;
    }

    void cancel(int id) override
    {
        if (pendingId == id) {
            pendingId = -1;
        }
    }

    void stopWorker() override { }

    void reportProgress(int done, int total)
    {
        emit progress(pendingId, done, total);
    }

    void finish(int id, const QStringList &lines)
    {
        Ocr::Result result;
        for (const QString &line : lines) {
            Ocr::Block block;
            block.text = line;
            result.blocks.append(block);
        }
        emit resultReady(id, result);
    }

    void fail(int id, const QString &error)
    {
        emit requestFailed(id, error);
    }
};

class OcrNoteTest : public QObject
{
    Q_OBJECT

private slots:
    void aTurnedSliceIsRecognisedFromItsStoredBands();
    void anUprightImageIsRecognisedAndKeptByItsUnit();
    void aTurnedSliceIsRecognisedOnce();
    void anEmptyAnswerIsAskedAgain();
    void aLateDialogueAnswerIsDropped();
    void theDialoguePanelShowsRecognitionProgress();
    void anUnavailableRecognizerSaysWhy();
    void theUprightSliceStacksItsBands();
    void aHugeUnitIsRecognisedFromABoundedImage();
    void aDraggedDialoguePanelKeepsItsPlace();
    void aDoubleClickReturnsTheDialoguePanelToTheGap();
    void aNoteKeepsItsPlaceInAnotherWindowSize();
    void theNoteIsAtLeastAReadableSize();
    void aNoteWithNoDialogueStaysOnScreen();
    void escapeDismissesTheNote();
    void escapeInTheTextDismissesTheNote();
    void theNoteTextCanBeEditedAndCopied();
    void theNoteCanBeReadAgain();
    void aReadAgainDropsTheAnswerKeptForTheUnit();
};

void OcrNoteTest::aTurnedSliceIsRecognisedFromItsStoredBands()
{
    // Given two stored bands of one page and a fake recognizer,
    // When the provider is asked for the dialogue,
    // Then it sends one upright image made of both bands, never the rotated page.
    QImage page(120, 200, QImage::Format_RGB32);
    page.fill(Qt::white);
    FakeRecognizer recognizer;
    Ocr::NoteProvider provider(&recognizer, [page](int) { return page; });

    QSignalSpy ready(&provider, &Webtoon::DialogueProvider::dialogueReady);
    const QVector<Webtoon::Slice> bands = { { 0, 0, 100 }, { 0, 100, 200 } };
    provider.request(1, bands);

    QTRY_COMPARE_WITH_TIMEOUT(recognizer.requests, 1, 5000);
    QCOMPARE(recognizer.lastImage.size(), QSize(120, 200));

    recognizer.finish(recognizer.pendingId, { QStringLiteral("hello") });
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 2000);
    QCOMPARE(ready.first().at(1).toStringList(), QStringList { QStringLiteral("hello") });
}

void OcrNoteTest::anUprightImageIsRecognisedAndKeptByItsUnit()
{
    // Given an upright image the render composed for a page manga,
    // When the same unit is announced again and then another one,
    // Then the unit's answer is cached and a different unit starts a new read.
    QImage page(100, 150, QImage::Format_RGB32);
    page.fill(Qt::white);
    FakeRecognizer recognizer;
    Ocr::NoteProvider provider(&recognizer, [](int) { return QImage(); });
    QSignalSpy ready(&provider, &Webtoon::DialogueProvider::dialogueReady);

    provider.requestImage(1, page, QStringLiteral("pages:2"));
    QTRY_COMPARE_WITH_TIMEOUT(recognizer.requests, 1, 5000);
    QCOMPARE(recognizer.lastImage.size(), QSize(100, 150));
    recognizer.finish(recognizer.pendingId, { QStringLiteral("from the page") });
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 2000);

    provider.requestImage(2, page, QStringLiteral("pages:2"));
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 2, 2000);
    QCOMPARE(recognizer.requests, 1);
    QCOMPARE(ready.last().at(1).toStringList(), QStringList { QStringLiteral("from the page") });

    provider.requestImage(3, page, QStringLiteral("pages:3"));
    QTRY_COMPARE_WITH_TIMEOUT(recognizer.requests, 2, 5000);
}

void OcrNoteTest::aTurnedSliceIsRecognisedOnce()
{
    // Given a slice that was already read,
    // When the reader turns back to it,
    // Then the cached answer is shown without another recognition.
    QImage page(80, 160, QImage::Format_RGB32);
    page.fill(Qt::white);
    FakeRecognizer recognizer;
    Ocr::NoteProvider provider(&recognizer, [page](int) { return page; });
    QSignalSpy ready(&provider, &Webtoon::DialogueProvider::dialogueReady);

    const QVector<Webtoon::Slice> bands = { { 0, 0, 160 } };
    provider.request(1, bands);
    QTRY_COMPARE_WITH_TIMEOUT(recognizer.requests, 1, 5000);
    recognizer.finish(recognizer.pendingId, { QStringLiteral("again") });
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 2000);

    provider.request(2, bands);
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 2, 2000);
    QCOMPARE(recognizer.requests, 1);
    QCOMPARE(ready.last().at(1).toStringList(), QStringList { QStringLiteral("again") });
}

void OcrNoteTest::anEmptyAnswerIsAskedAgain()
{
    // Given a unit the recognizer read and found no words in,
    // When the reader turns back to it,
    // Then the unit is read again: an empty answer is not a fact of the session.
    QImage page(80, 160, QImage::Format_RGB32);
    page.fill(Qt::white);
    FakeRecognizer recognizer;
    Ocr::NoteProvider provider(&recognizer, [page](int) { return page; });
    QSignalSpy ready(&provider, &Webtoon::DialogueProvider::dialogueReady);

    const QVector<Webtoon::Slice> bands = { { 0, 0, 160 } };
    provider.request(1, bands);
    QTRY_COMPARE_WITH_TIMEOUT(recognizer.requests, 1, 5000);
    recognizer.finish(recognizer.pendingId, { });
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 2000);
    QVERIFY(ready.first().at(1).toStringList().isEmpty());

    provider.request(2, bands);
    QTRY_COMPARE_WITH_TIMEOUT(recognizer.requests, 2, 5000);
}

void OcrNoteTest::aLateDialogueAnswerIsDropped()
{
    // Given a recognition that is still running for one slice,
    // When the reader turns to another slice and the old answer arrives,
    // Then the old token is not shown on the new page.
    QImage page(80, 160, QImage::Format_RGB32);
    page.fill(Qt::white);
    FakeRecognizer recognizer;
    Ocr::NoteProvider provider(&recognizer, [page](int) { return page; });
    QSignalSpy ready(&provider, &Webtoon::DialogueProvider::dialogueReady);

    provider.request(1, { { 0, 0, 80 } });
    QTRY_COMPARE_WITH_TIMEOUT(recognizer.requests, 1, 5000);
    const int staleId = recognizer.pendingId;

    provider.request(2, { { 0, 80, 160 } });
    QTRY_COMPARE_WITH_TIMEOUT(recognizer.requests, 2, 5000);
    recognizer.finish(staleId, { QStringLiteral("stale") });
    QTest::qWait(100);
    QCOMPARE(ready.count(), 0);

    recognizer.finish(recognizer.pendingId, { QStringLiteral("fresh") });
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 2000);
    QCOMPARE(ready.first().at(0).toInt(), 2);
    QCOMPARE(ready.first().at(1).toStringList(), QStringList { QStringLiteral("fresh") });
}

void OcrNoteTest::theDialoguePanelShowsRecognitionProgress()
{
    // Given a recognition in flight,
    // When the worker reports a tile,
    // Then the provider echoes it for the slice on screen.
    QImage page(80, 160, QImage::Format_RGB32);
    page.fill(Qt::white);
    FakeRecognizer recognizer;
    Ocr::NoteProvider provider(&recognizer, [page](int) { return page; });
    QSignalSpy progress(&provider, &Webtoon::DialogueProvider::dialogueProgress);

    provider.request(7, { { 0, 0, 160 } });
    QTRY_COMPARE_WITH_TIMEOUT(recognizer.requests, 1, 5000);
    recognizer.reportProgress(1, 3);

    QTRY_COMPARE_WITH_TIMEOUT(progress.count(), 1, 2000);
    QCOMPARE(progress.first().at(0).toInt(), 7);
    QCOMPARE(progress.first().at(1).toInt(), 1);
    QCOMPARE(progress.first().at(2).toInt(), 3);
}

void OcrNoteTest::anUnavailableRecognizerSaysWhy()
{
    // Given no usable OCR model,
    // When a turned slice is announced,
    // Then the panel is told, not left waiting forever.
    QImage page(80, 160, QImage::Format_RGB32);
    page.fill(Qt::white);
    FakeRecognizer recognizer;
    recognizer.available = false;
    Ocr::NoteProvider provider(&recognizer, [page](int) { return page; });
    QSignalSpy failed(&provider, &Webtoon::DialogueProvider::dialogueFailed);

    provider.request(1, { { 0, 0, 160 } });
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 5000);
    QCOMPARE(failed.first().at(0).toInt(), 1);
    QCOMPARE(failed.first().at(1).toString(), QStringLiteral("no model"));
}

void OcrNoteTest::theUprightSliceStacksItsBands()
{
    // Given one page 10 px wide and two bands of different heights,
    // When the slice is composed,
    // Then the result is as tall as both bands together.
    QImage page(10, 30, QImage::Format_RGB32);
    page.fill(Qt::black);
    QString error;
    const QImage composed = Webtoon::composeUprightSlice(
            { { 0, 0, 10 }, { 0, 10, 30 } },
            [page](int) { return page; },
            &error);

    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(composed.size(), QSize(10, 30));
}

void OcrNoteTest::aHugeUnitIsRecognisedFromABoundedImage()
{
    // Given a page far taller than a recognizer should ever be handed,
    // When the note reads the dialogue of the whole page,
    // Then the image it sends is scaled inside the bound, with the shape of the
    // page kept: the recognizer must not be given a strip it has to shrink
    // itself, nor a thumbnail whose words cannot be read.
    QImage page(800, 9633, QImage::Format_RGB32);
    page.fill(Qt::white);
    FakeRecognizer recognizer;
    Ocr::NoteProvider provider(&recognizer, [page](int) { return page; });

    provider.request(1, { { 0, 0, 9633 } });
    QTRY_COMPARE_WITH_TIMEOUT(recognizer.requests, 1, 5000);

    const QImage sent = recognizer.lastImage;
    QVERIFY2(!sent.isNull(), "the recognizer was handed no image");
    QVERIFY2(qint64(sent.width()) * sent.height() <= Webtoon::kMaxRecognisedPixels,
             qPrintable(QStringLiteral("sent %1x%2").arg(sent.width()).arg(sent.height())));
    const qreal stored = qreal(page.width()) / page.height();
    const qreal recognised = qreal(sent.width()) / sent.height();
    QVERIFY2(qAbs(stored - recognised) < 0.01,
             qPrintable(QStringLiteral("shape %1 against %2").arg(recognised).arg(stored)));
    QVERIFY2(sent.width() >= 300, "the bound must not turn the page into a thumbnail");
}

void OcrNoteTest::aDraggedDialoguePanelKeepsItsPlace()
{
    // Given a note placed in the gap above a page,
    // When the reader drags it somewhere else and the page moves,
    // Then the chosen place is kept instead of being recomputed per page.
    QWidget host;
    host.resize(800, 600);
    Ocr::NotePanel panel(&host);
    panel.restorePosition(QPoint(-1, -1));
    panel.setLines({ QStringLiteral("line") });
    panel.placeAbove(QRect(200, 300, 400, 200));
    const QPoint automatic = panel.pos();
    QVERIFY(!panel.hasManualPosition());

    QSignalSpy changed(&panel, &Ocr::NotePanel::positionChanged);
    // The words are a text field now: the card is dragged by its header.
    const QPoint start(panel.width() / 2, 30);
    const QPoint global = panel.mapToGlobal(start);
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(start), QPointF(global),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&panel, &press);
    QMouseEvent move(QEvent::MouseMove, QPointF(start + QPoint(20, 20)),
                     QPointF(global + QPoint(20, 20)), Qt::NoButton, Qt::LeftButton,
                     Qt::NoModifier);
    QApplication::sendEvent(&panel, &move);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(start + QPoint(20, 20)),
                        QPointF(global + QPoint(20, 20)), Qt::LeftButton, Qt::NoButton,
                        Qt::NoModifier);
    QApplication::sendEvent(&panel, &release);

    QVERIFY(panel.hasManualPosition());
    QVERIFY(panel.pos() != automatic);
    QCOMPARE(changed.count(), 1);
    const QPoint manual = panel.pos();

    panel.placeAbove(QRect(0, 500, 800, 100));
    QCOMPARE(panel.pos(), manual);
}

void OcrNoteTest::aDoubleClickReturnsTheDialoguePanelToTheGap()
{
    // Given a note the reader moved,
    // When the note is double-clicked,
    // Then the manual place is forgotten and the page-gap rule takes over again.
    QWidget host;
    host.resize(800, 600);
    Ocr::NotePanel panel(&host);
    panel.restorePosition(QPoint(10, 10));
    panel.setLines({ QStringLiteral("line") });
    QVERIFY(panel.hasManualPosition());

    QSignalSpy changed(&panel, &Ocr::NotePanel::positionChanged);
    const QPoint center(panel.width() / 2, 30);
    QMouseEvent doubleClick(QEvent::MouseButtonDblClick, QPointF(center),
                            QPointF(panel.mapToGlobal(center)), Qt::LeftButton,
                            Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&panel, &doubleClick);

    QVERIFY(!panel.hasManualPosition());
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.first().at(0).toPoint(), QPoint(-1, -1));

    panel.placeAbove(QRect(200, 300, 400, 200));
    QVERIFY(panel.pos().y() < 300);
}

void OcrNoteTest::aNoteKeepsItsPlaceInAnotherWindowSize()
{
    // Given a note the reader put at a quarter of the width and half the height,
    // When the reader's window is twice as large,
    // Then the note is at the same relative place, not the same pixels.
    QWidget host;
    host.resize(800, 600);
    Ocr::NotePanel panel(&host);
    panel.restorePositionFraction(QPointF(0.25, 0.5));
    panel.setLines({ QStringLiteral("line") });
    panel.placeAbove(QRect(0, 100, 800, 500));
    QCOMPARE(panel.pos(), QPoint(200, 300));

    host.resize(1600, 1200);
    panel.placeAbove(QRect(0, 200, 1600, 1000));
    QCOMPARE(panel.pos(), QPoint(400, 600));

    // The page-gap rule is the absence of a fraction, not a zero point.
    panel.restorePositionFraction(QPointF(-1, -1));
    QVERIFY(!panel.hasManualPosition());
}

void OcrNoteTest::theNoteIsAtLeastAReadableSize()
{
    // Given a note with one short line on a wide view,
    // When it is sized,
    // Then it keeps the readable minimum of the card design instead of
    // collapsing to the width of the words.
    QWidget host;
    host.resize(1200, 800);
    Ocr::NotePanel panel(&host);
    panel.setUnitTitle(QStringLiteral("Page 3 · slice 1"));
    panel.setLines({ QStringLiteral("hello") });

    QVERIFY(panel.width() >= Ocr::NotePanel::minimumWidth());
    QVERIFY(panel.height() >= Ocr::NotePanel::minimumHeight());
    QVERIFY(Ocr::NotePanel::bodyFontPixelSize() >= 15);
    // The card stays inside the width the page area gives it.
    QVERIFY(panel.width() <= 560 + 2 * 8);
}

void OcrNoteTest::aNoteWithNoDialogueStaysOnScreen()
{
    // Given a recognition that found no words,
    // When the answer is handed to the note,
    // Then the card stays and says so, instead of vanishing.
    QWidget host;
    host.resize(1200, 800);
    Ocr::NotePanel panel(&host);
    panel.setUnitTitle(QStringLiteral("Page 3 · slice 1"));
    panel.setMessage(QStringLiteral("Recognising the dialogue..."));
    panel.setLines({ });

    QVERIFY(!panel.isHidden());
    QVERIFY(panel.isEmptyState());
    QVERIFY(!panel.isRecognising());
}

void OcrNoteTest::escapeDismissesTheNote()
{
    // Given a card on screen,
    // When the reader presses Esc and then turns another page,
    // Then the card is gone for that unit and comes back for the next one.
    QWidget host;
    host.resize(1200, 800);
    Ocr::NotePanel panel(&host);
    panel.setUnitTitle(QStringLiteral("Page 3 · slice 1"));
    panel.setLines({ QStringLiteral("hello") });
    QVERIFY(!panel.isHidden());

    QSignalSpy dismissed(&panel, &Ocr::NotePanel::dismissed);
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(&panel, &escape);
    QVERIFY(panel.isHidden());
    QCOMPARE(dismissed.count(), 1);

    panel.setUnitTitle(QStringLiteral("Page 4 · slice 1"));
    panel.setMessage(QStringLiteral("Recognising the dialogue..."));
    QVERIFY(!panel.isHidden());
}

void OcrNoteTest::escapeInTheTextDismissesTheNote()
{
    // Given the focus in the words themselves,
    // When Esc is pressed there,
    // Then the card is put away, as it is from the card's own surface.
    QWidget host;
    host.resize(1200, 800);
    Ocr::NotePanel panel(&host);
    panel.setUnitTitle(QStringLiteral("Page 3 · slice 1"));
    panel.setLines({ QStringLiteral("hello") });

    auto *edit = panel.findChild<QPlainTextEdit *>(QStringLiteral("ocrNoteText"));
    QVERIFY(edit != nullptr);
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(edit, &escape);
    QVERIFY(panel.isHidden());
}

void OcrNoteTest::theNoteTextCanBeEditedAndCopied()
{
    // Given a card of recognised words,
    // When the reader corrects a line and presses Copy,
    // Then the corrected text is what the clipboard holds.
    QWidget host;
    host.resize(1200, 800);
    Ocr::NotePanel panel(&host);
    panel.setUnitTitle(QStringLiteral("Page 3 · slice 1"));
    panel.setLines({ QStringLiteral("first line") });

    auto *edit = panel.findChild<QPlainTextEdit *>(QStringLiteral("ocrNoteText"));
    QVERIFY(edit != nullptr);
    QVERIFY(!edit->isReadOnly());
    QCOMPARE(edit->toPlainText(), QStringLiteral("first line"));
    edit->setPlainText(QStringLiteral("first line corrected"));
    QCOMPARE(panel.text(), QStringLiteral("first line corrected"));

    auto *copy = panel.findChild<QToolButton *>(QStringLiteral("ocrNoteCopy"));
    QVERIFY(copy != nullptr);
    QVERIFY(copy->isEnabled());
    QTest::mouseClick(copy, Qt::LeftButton);
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("first line corrected"));
}

void OcrNoteTest::theNoteCanBeReadAgain()
{
    // Given a card with an answer,
    // When Recognize again is pressed,
    // Then the card asks its owner to read the unit again, and it cannot ask
    // twice while the first ask is running.
    QWidget host;
    host.resize(1200, 800);
    Ocr::NotePanel panel(&host);
    panel.setUnitTitle(QStringLiteral("Page 3 · slice 1"));
    panel.setLines({ QStringLiteral("words") });

    auto *again = panel.findChild<QToolButton *>(QStringLiteral("ocrNoteRerecognise"));
    QVERIFY(again != nullptr);
    QVERIFY(again->isEnabled());
    QSignalSpy requested(&panel, &Ocr::NotePanel::reRecogniseRequested);
    QTest::mouseClick(again, Qt::LeftButton);
    QCOMPARE(requested.count(), 1);

    panel.setMessage(QStringLiteral("Recognising the dialogue..."));
    panel.setProgress(0, 0);
    QVERIFY(!again->isEnabled());
}

void OcrNoteTest::aReadAgainDropsTheAnswerKeptForTheUnit()
{
    // Given a unit whose answer is kept,
    // When the reader asks for it again,
    // Then the recognizer is asked a second time instead of the cache answering.
    QImage page(100, 150, QImage::Format_RGB32);
    page.fill(Qt::white);
    FakeRecognizer recognizer;
    Ocr::NoteProvider provider(&recognizer, [](int) { return QImage(); });
    QSignalSpy ready(&provider, &Webtoon::DialogueProvider::dialogueReady);

    provider.requestImage(1, page, QStringLiteral("pages:2"));
    QTRY_COMPARE_WITH_TIMEOUT(recognizer.requests, 1, 5000);
    recognizer.finish(recognizer.pendingId, { QStringLiteral("kept") });
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 2000);

    provider.requestImage(2, page, QStringLiteral("pages:2"));
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 2, 2000);
    QCOMPARE(recognizer.requests, 1);

    provider.invalidate();
    provider.requestImage(3, page, QStringLiteral("pages:2"));
    QTRY_COMPARE_WITH_TIMEOUT(recognizer.requests, 2, 5000);
}

QTEST_MAIN(OcrNoteTest)

#include "main.moc"
