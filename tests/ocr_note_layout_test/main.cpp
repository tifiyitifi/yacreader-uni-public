#include "ocr/ocr_note_layout.h"

#include <QRect>
#include <QTest>

class OcrNoteLayoutTest : public QObject
{
    Q_OBJECT

private slots:
    void theDialoguePanelSitsInTheGapAboveThePage();
    void theDialoguePanelIsCentredOnThePage();
    void theDialoguePanelPinsToTheTopWhenTheGapIsShort();
    void theDialoguePanelStaysInsideTheView();
    void theDialoguePanelKeepsAnInsetFromTheTopOfTheView();
    void theDialoguePanelStaysClearOfTheToolWindow();
    void theDialoguePanelStaysRightOfALeftToolWindow();
};

void OcrNoteLayoutTest::theDialoguePanelSitsInTheGapAboveThePage()
{
    // Given a view 1000x800 and a 600x400 page centred at y = 250,
    // When the note wants 200x120,
    // Then it ends above the page and keeps a margin from it.
    const QRect viewport(0, 0, 1000, 800);
    const QRect page(200, 250, 600, 400);
    const QRect placed = Ocr::noteRect(viewport, page, QSize(200, 120), 8);

    QCOMPARE(placed.size(), QSize(200, 120));
    QCOMPARE(placed.bottom(), page.top() - 8 - 1);
    QVERIFY(placed.top() >= 0);
}

void OcrNoteLayoutTest::theDialoguePanelIsCentredOnThePage()
{
    // Given a page that is not centred in the view,
    // When the note is placed,
    // Then its centre is the page's centre, as far as the view allows.
    const QRect viewport(0, 0, 1000, 800);
    const QRect page(260, 300, 400, 300);
    const QRect placed = Ocr::noteRect(viewport, page, QSize(200, 100));

    QCOMPARE(placed.center().x(), page.center().x());
}

void OcrNoteLayoutTest::theDialoguePanelPinsToTheTopWhenTheGapIsShort()
{
    // Given a page whose top is 40 px below the view and a note 120 px tall,
    // When it is placed,
    // Then it sits at the very top and covers part of the page.
    const QRect viewport(0, 0, 1000, 800);
    const QRect page(100, 40, 800, 600);
    const QRect placed = Ocr::noteRect(viewport, page, QSize(300, 120), 8);

    QCOMPARE(placed.top(), 0);
    QCOMPARE(placed.height(), 120);
    QVERIFY(placed.bottom() > page.top());
}

void OcrNoteLayoutTest::theDialoguePanelStaysInsideTheView()
{
    // Given a page wider than the view and a note wider than both,
    // When it is placed,
    // Then it is clipped to the view horizontally and never starts outside it.
    const QRect viewport(0, 0, 500, 400);
    const QRect page(-200, 10, 900, 300);
    const QRect placed = Ocr::noteRect(viewport, page, QSize(900, 300), 10);

    QVERIFY(viewport.contains(placed));
    QCOMPARE(placed.left(), 10);
    QCOMPARE(placed.width(), 480);
}

void OcrNoteLayoutTest::theDialoguePanelKeepsAnInsetFromTheTopOfTheView()
{
    // Given a page whose top is only 40 px below the view and a 120 px card,
    // When it is placed with a top inset,
    // Then it does not sit flush against the reader's top edge.
    const QRect viewport(0, 0, 1000, 800);
    const QRect page(100, 40, 800, 600);
    const QRect placed = Ocr::noteRect(viewport, page, QSize(300, 120), 16, 12);

    QCOMPARE(placed.top(), 12);
    QCOMPARE(placed.height(), 120);
    QVERIFY(placed.bottom() > page.top());
}

void OcrNoteLayoutTest::theDialoguePanelStaysClearOfTheToolWindow()
{
    // Given a tool window on the right of the page,
    // When the card is placed,
    // Then it is laid out in the page area beside it and never covers it.
    const QRect viewport(0, 0, 1000, 800);
    const QRect page(40, 300, 900, 400);
    const QRect toolWindow(700, 150, 280, 600);
    const QRect placed = Ocr::noteRect(viewport, page, QSize(560, 120), 16, 12, toolWindow);

    QVERIFY(!placed.intersects(toolWindow));
    QVERIFY(placed.right() <= toolWindow.left() - 17);
    QVERIFY(placed.width() <= 560);
    QVERIFY(placed.width() >= 280);

    // A tool window that leaves too little room narrows the card instead of
    // pushing it off the page.
    const QRect narrow = Ocr::noteRect(viewport, page, QSize(560, 120), 16, 12,
                                       QRect(360, 150, 600, 600));
    QVERIFY(!narrow.intersects(QRect(360, 150, 600, 600)));
    QVERIFY(narrow.width() < 560);
    QVERIFY(narrow.width() >= 280);
}

void OcrNoteLayoutTest::theDialoguePanelStaysRightOfALeftToolWindow()
{
    // Given a tool window on the left of the page,
    // When the card is placed,
    // Then it takes the side the page has room on, whichever side the window
    // is on.
    const QRect viewport(0, 0, 1000, 800);
    const QRect page(40, 300, 900, 400);
    const QRect toolWindow(0, 150, 280, 600);
    const QRect placed = Ocr::noteRect(viewport, page, QSize(560, 120), 16, 12, toolWindow);

    QVERIFY(!placed.intersects(toolWindow));
    QVERIFY(placed.left() >= toolWindow.right() + 17);
    QVERIFY(placed.right() <= viewport.right() - 16);
}

QTEST_MAIN(OcrNoteLayoutTest)

#include "main.moc"
