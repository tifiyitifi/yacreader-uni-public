#include "configuration.h"
#include "panels/floating_panel.h"
#include "panels/panel_layout_store.h"
#include "panels/tool_drag_controller.h"
#include "panels/tool_panel.h"
#include "panels/tool_section.h"
#include "theme_manager.h"

#include <QApplication>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <cmath>

using YACReader::Panels::PanelLayoutStore;
using YACReader::Panels::ToolPanel;
using YACReader::Panels::ToolSection;

namespace {

QSettings *testSettings = nullptr;

// A parent that records the page keys the window hands back to the reader.
class KeyCatcher : public QWidget
{
public:
    QList<int> keys;

protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        keys.append(event->key());
        QWidget::keyPressEvent(event);
    }
};

ToolSection *addSection(ToolPanel &panel, const QString &id, int height = 60, const QString &title = QString())
{
    auto *section = new ToolSection(id);
    section->setTitle(title.isEmpty() ? id : title);
    auto *body = new QLabel(QStringLiteral("body"));
    body->setMinimumHeight(height);
    section->setContent(body);
    panel.addSection(section);
    return section;
}

qreal relativeLuminance(const QColor &color)
{
    const auto channel = [](qreal value) {
        value /= 255.0;
        return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(color.red()) + 0.7152 * channel(color.green()) + 0.0722 * channel(color.blue());
}

qreal contrastRatio(const QColor &first, const QColor &second)
{
    const qreal a = relativeLuminance(first);
    const qreal b = relativeLuminance(second);
    return (qMax(a, b) + 0.05) / (qMin(a, b) + 0.05);
}

// A colour with alpha, composited over an opaque ground.
QColor compositedOver(const QColor &color, const QColor &behind)
{
    const qreal alpha = color.alphaF();
    return QColor(qRound(color.red() * alpha + behind.red() * (1.0 - alpha)),
                  qRound(color.green() * alpha + behind.green() * (1.0 - alpha)),
                  qRound(color.blue() * alpha + behind.blue() * (1.0 - alpha)));
}

} // namespace

class ToolPanelTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void init();
    void aCollapsedSectionShowsOnlyItsHeader();
    void theToolsComeBeforeTheSections();
    void aFoldIsRememberedForTheSectionId();
    void aDoubleClickOnATitleFoldsTheSection();
    void theOrderOfTheSectionsSurvivesAReopen();
    void aDroppedSectionLandsAtTheInsertionLine();
    void aCancelledDragLeavesTheOrderAlone();
    void aHiddenSectionIsNotShownByAReorder();
    void aSectionDraggedOutBecomesItsOwnWindow();
    void aDetachedSectionComesBackAsItsOwnWindow();
    void aSectionDroppedOnAnotherPanelJoinsIt();
    void theEscapeKeyCancelsASectionDrag();
    void resettingTheLayoutRestoresTheDefaultSections();
    void theStatusLineStaysAboveTheSections();
    void aStatusUpdateKeepsTheHeightItDidNotRelease();
    void theWindowTitleMovesTheWindowNotTheSections();
    void theGearOpensTheSettingsSection();
    void aPageKeyPressedOnAButtonReachesTheReader();
    void aFieldKeepsItsOwnKeys();
    void theWheelScrollsTheSectionOverAnUnfocusedField();
    void theWindowGroundFollowsTheReaderTheme();
    void theSectionGroundIsNotTheSystemPalette();
    void theToolWindowColoursStayReadableOnEveryTheme();
    void cleanupTestCase();
};

void ToolPanelTest::initTestCase()
{
    static QTemporaryDir dir;
    QVERIFY(dir.isValid());
    testSettings = new QSettings(dir.filePath(QStringLiteral("YACReader.ini")), QSettings::IniFormat);
    Configuration::getConfiguration().load(testSettings);
}

void ToolPanelTest::init()
{
    PanelLayoutStore::shared().reset();
    // Every slot starts from the fallback colours: a slot that sets a theme and
    // fails halfway must not colour the next one.
    ThemeManager::instance().setTheme(Theme());
}

void ToolPanelTest::aCollapsedSectionShowsOnlyItsHeader()
{
    ToolPanel panel;
    auto *section = addSection(panel, QStringLiteral("page"), 120);
    panel.show();
    QTest::qWait(10);

    const int openHeight = section->height();
    auto *body = section->findChild<QWidget *>(QStringLiteral("toolSectionBody"));
    QVERIFY(body != nullptr);
    QVERIFY(section->content() != nullptr);
    QVERIFY(!body->isHidden());

    section->setCollapsed(true);
    QTest::qWait(10);
    QVERIFY(section->isCollapsed());
    QVERIFY(body->isHidden());
    QCOMPARE(section->height(), section->header()->height());
    QVERIFY(section->height() < openHeight);
    QVERIFY(section->collapseButton()->isChecked());

    section->setCollapsed(false);
    QTest::qWait(10);
    QVERIFY(!section->isCollapsed());
    QVERIFY(!body->isHidden());
    QVERIFY(section->height() > section->header()->height());
}

void ToolPanelTest::theToolsComeBeforeTheSections()
{
    // Given a window holding a flat set of tools and one section,
    // When both are shown,
    // Then the tools sit above the sections and are not a section themselves:
    // nothing has to be opened to reach them.
    ToolPanel panel;
    panel.setLayoutId(QStringLiteral("flat"));
    panel.show();
    auto *tools = new QLabel(QStringLiteral("tools"));
    tools->setObjectName(QStringLiteral("flatTools"));
    panel.setContent(tools);
    auto *section = addSection(panel, QStringLiteral("settings"), 80);
    QTest::qWait(10);

    QCOMPARE(panel.contentWidget(), tools);
    QVERIFY(panel.sections().contains(section));
    QVERIFY(!tools->isHidden());
    QVERIFY(tools->mapTo(&panel, QPoint(0, 0)).y() < section->mapTo(&panel, QPoint(0, 0)).y());

    // Hiding the section leaves the tools alone.
    panel.setSectionVisible(section->id(), false);
    QTest::qWait(10);
    QVERIFY(!tools->isHidden());
}

void ToolPanelTest::aFoldIsRememberedForTheSectionId()
{
    {
        ToolSection section(QStringLiteral("cut"));
        section.setContent(new QLabel(QStringLiteral("body")));
        section.setCollapsed(true);
    }
    // A later build finds the same block folded, whichever window holds it.
    ToolSection reopened(QStringLiteral("cut"));
    reopened.setContent(new QLabel(QStringLiteral("body")));
    QVERIFY(reopened.isCollapsed());
    auto *reopenedBody = reopened.findChild<QWidget *>(QStringLiteral("toolSectionBody"));
    QVERIFY(reopenedBody != nullptr);
    QVERIFY(reopenedBody->isHidden());

    ToolSection other(QStringLiteral("view"));
    other.setContent(new QLabel(QStringLiteral("body")));
    QVERIFY(!other.isCollapsed());
}

void ToolPanelTest::aDoubleClickOnATitleFoldsTheSection()
{
    ToolPanel panel;
    auto *section = addSection(panel, QStringLiteral("page"), 80);
    panel.show();
    QTest::qWait(10);
    QVERIFY(!section->isCollapsed());

    auto *handle = section->dragHandle();
    const QPoint origin = handle->mapToGlobal(QPoint(4, 4));
    QMouseEvent doubleClick(QEvent::MouseButtonDblClick, QPointF(4, 4), QPointF(origin), Qt::LeftButton,
                            Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(handle, &doubleClick);
    QVERIFY(section->isCollapsed());

    QApplication::sendEvent(handle, &doubleClick);
    QVERIFY(!section->isCollapsed());
}

void ToolPanelTest::theOrderOfTheSectionsSurvivesAReopen()
{
    {
        ToolPanel panel;
        panel.setHostId(QStringLiteral("test.host.order"));
        addSection(panel, QStringLiteral("a"));
        addSection(panel, QStringLiteral("b"));
        addSection(panel, QStringLiteral("c"));
        panel.applySectionOrder({ QStringLiteral("c"), QStringLiteral("a") });
        QCOMPARE(panel.sectionOrder(), (QStringList { QStringLiteral("c"), QStringLiteral("a"), QStringLiteral("b") }));
        panel.storeSectionOrder();
    }
    {
        ToolPanel panel;
        panel.setHostId(QStringLiteral("test.host.order"));
        addSection(panel, QStringLiteral("a"));
        addSection(panel, QStringLiteral("b"));
        addSection(panel, QStringLiteral("c"));
        panel.restoreSectionOrder();
        QCOMPARE(panel.sectionOrder(), (QStringList { QStringLiteral("c"), QStringLiteral("a"), QStringLiteral("b") }));
    }
}

void ToolPanelTest::aDroppedSectionLandsAtTheInsertionLine()
{
    // The parent is declared first so it outlives the panel it owns.
    QWidget parent;
    parent.resize(900, 700);
    parent.show();
    ToolPanel panel(&parent);
    panel.setHostId(QStringLiteral("test.host.drop"));
    auto *a = addSection(panel, QStringLiteral("a"));
    addSection(panel, QStringLiteral("b"));
    auto *c = addSection(panel, QStringLiteral("c"));
    panel.resize(340, 620);
    panel.show();
    QTest::qWait(30);

    // The top of the last block: the line goes before it.
    const QPoint target = c->mapTo(&panel, QPoint(c->width() / 2, 2));
    panel.beginSectionDrag(a);
    panel.updateSectionDrag(target);
    QCOMPARE(panel.dragInsertIndex(), 1);
    panel.finishSectionDrag();

    QCOMPARE(panel.sectionOrder(), (QStringList { QStringLiteral("b"), QStringLiteral("a"), QStringLiteral("c") }));
    QCOMPARE(PanelLayoutStore::shared().hostSections(QStringLiteral("test.host.drop")),
             (QStringList { QStringLiteral("b"), QStringLiteral("a"), QStringLiteral("c") }));

    // The bottom of the window is after the last block.
    panel.beginSectionDrag(a);
    panel.updateSectionDrag(QPoint(10, panel.height() - 4));
    QCOMPARE(panel.dragInsertIndex(), 2);
    panel.finishSectionDrag();
    QCOMPARE(panel.sectionOrder(), (QStringList { QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("a") }));
}

void ToolPanelTest::aCancelledDragLeavesTheOrderAlone()
{
    ToolPanel panel;
    auto *a = addSection(panel, QStringLiteral("a"));
    addSection(panel, QStringLiteral("b"));
    auto *c = addSection(panel, QStringLiteral("c"));
    panel.resize(340, 620);
    panel.show();
    QTest::qWait(20);

    panel.beginSectionDrag(c);
    panel.updateSectionDrag(a->mapTo(&panel, QPoint(4, 2)));
    QCOMPARE(panel.dragInsertIndex(), 0);
    QVERIFY(panel.isDraggingSection());
    panel.cancelSectionDrag();
    QVERIFY(!panel.isDraggingSection());
    QCOMPARE(panel.sectionOrder(), (QStringList { QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c") }));
}

void ToolPanelTest::aHiddenSectionIsNotShownByAReorder()
{
    ToolPanel panel;
    panel.setHostId(QStringLiteral("test.host.hidden"));
    addSection(panel, QStringLiteral("a"));
    auto *b = addSection(panel, QStringLiteral("b"));
    addSection(panel, QStringLiteral("c"));

    panel.setSectionVisible(QStringLiteral("b"), false);
    QVERIFY(b->isHidden());
    QVERIFY(!panel.isSectionVisible(QStringLiteral("b")));

    panel.applySectionOrder({ QStringLiteral("c"), QStringLiteral("b"), QStringLiteral("a") });
    QVERIFY(b->isHidden());
    QCOMPARE(panel.sectionOrder(), (QStringList { QStringLiteral("c"), QStringLiteral("b"), QStringLiteral("a") }));
}

void ToolPanelTest::aSectionDraggedOutBecomesItsOwnWindow()
{
    // The pane is the parent the windows share: a torn-off block moves beside
    // the window it came from, not inside it.
    QWidget pane;
    pane.resize(1000, 760);
    pane.show();
    ToolPanel panel(&pane);
    panel.setHostId(QStringLiteral("test.host.tear"));
    panel.resize(340, 500);
    panel.show();
    auto *a = addSection(panel, QStringLiteral("a"));
    addSection(panel, QStringLiteral("b"));
    QTest::qWait(30);

    const QPoint outside = panel.mapToGlobal(QPoint(-140, 240));
    panel.dragController()->press(a, a->dragHandle()->mapToGlobal(QPoint(6, 6)));
    panel.dragController()->move(outside);
    QVERIFY(panel.dragController()->isDragging());
    panel.dragController()->release(outside);
    QTest::qWait(20);

    QCOMPARE(panel.sectionOrder(), QStringList { QStringLiteral("b") });
    const QList<ToolPanel *> windows = pane.findChildren<ToolPanel *>();
    QCOMPARE(windows.size(), 2);
    ToolPanel *torn = nullptr;
    for (ToolPanel *window : windows) {
        if (window != &panel) {
            torn = window;
        }
    }
    QVERIFY(torn != nullptr);
    QCOMPARE(torn->sectionOrder(), QStringList { QStringLiteral("a") });
    QVERIFY(torn->isVisible());
    QVERIFY(PanelLayoutStore::shared().sectionDetached(QStringLiteral("a")));
    // The block lands where the pointer let go, with the header still under it.
    const QPoint dropped = pane.mapFromGlobal(outside);
    QVERIFY(qAbs(torn->pos().x() - dropped.x()) < 60);
    QVERIFY(qAbs(torn->pos().y() - dropped.y()) < 60);
}

void ToolPanelTest::aDetachedSectionComesBackAsItsOwnWindow()
{
    QWidget pane;
    pane.resize(1000, 760);
    pane.show();
    ToolPanel panel(&pane);
    panel.setHostId(QStringLiteral("test.host.restore"));
    panel.resize(340, 500);
    panel.show();
    addSection(panel, QStringLiteral("a"));
    addSection(panel, QStringLiteral("b"));
    QTest::qWait(20);

    // The previous opening left a torn off: the block must come back in a
    // window of its own rather than in the window it started in.
    PanelLayoutStore::shared().setSectionDetached(QStringLiteral("a"), true);
    panel.restoreDetachedSections();
    QTest::qWait(20);

    QCOMPARE(panel.sectionOrder(), QStringList { QStringLiteral("b") });
    const QList<ToolPanel *> windows = pane.findChildren<ToolPanel *>();
    QCOMPARE(windows.size(), 2);
    ToolPanel *restored = nullptr;
    for (ToolPanel *window : windows) {
        if (window != &panel) {
            restored = window;
        }
    }
    QVERIFY(restored != nullptr);
    QCOMPARE(restored->sectionOrder(), QStringList { QStringLiteral("a") });
    // The pane decides whether the window is shown, so a hidden book does not
    // leave a window behind.
    QVERIFY(!restored->isVisible());
}

void ToolPanelTest::aSectionDroppedOnAnotherPanelJoinsIt()
{
    QWidget pane;
    pane.resize(1100, 800);
    pane.show();
    ToolPanel left(&pane);
    left.setHostId(QStringLiteral("test.host.merge.left"));
    left.resize(340, 520);
    left.show();
    // An explicit place, not a plain move: a panel at its default corner goes
    // back to that corner when it is shown, which would put the two on top of
    // each other.
    left.applyPosition(QPoint(20, 40));
    auto *a = addSection(left, QStringLiteral("a"));
    auto *b = addSection(left, QStringLiteral("b"));

    ToolPanel right(&pane);
    right.setHostId(QStringLiteral("test.host.merge.right"));
    right.resize(340, 520);
    right.show();
    right.applyPosition(QPoint(700, 40));
    addSection(right, QStringLiteral("x"));
    auto *y = addSection(right, QStringLiteral("y"));
    QTest::qWait(40);

    // a crosses the pane and lands above y.
    const QPoint drop = y->mapToGlobal(QPoint(y->width() / 2, 2));
    left.dragController()->press(a, a->dragHandle()->mapToGlobal(QPoint(6, 6)));
    left.dragController()->move(drop);
    left.dragController()->release(drop);
    QTest::qWait(20);

    QCOMPARE(left.sectionOrder(), QStringList { QStringLiteral("b") });
    QCOMPARE(right.sectionOrder(), (QStringList { QStringLiteral("x"), QStringLiteral("a"), QStringLiteral("y") }));
    QVERIFY(!PanelLayoutStore::shared().sectionDetached(QStringLiteral("a")));

    // And back again: y returns above b.
    const QPoint back = b->mapToGlobal(QPoint(b->width() / 2, 2));
    right.dragController()->press(y, y->dragHandle()->mapToGlobal(QPoint(6, 6)));
    right.dragController()->move(back);
    right.dragController()->release(back);
    QTest::qWait(20);
    QCOMPARE(right.sectionOrder(), (QStringList { QStringLiteral("x"), QStringLiteral("a") }));
    QCOMPARE(left.sectionOrder(), (QStringList { QStringLiteral("y"), QStringLiteral("b") }));
}

void ToolPanelTest::theEscapeKeyCancelsASectionDrag()
{
    QWidget pane;
    pane.resize(1000, 760);
    pane.show();
    ToolPanel panel(&pane);
    panel.resize(340, 520);
    panel.move(20, 20);
    panel.show();
    auto *a = addSection(panel, QStringLiteral("a"));
    addSection(panel, QStringLiteral("b"));
    auto *c = addSection(panel, QStringLiteral("c"));
    QTest::qWait(30);

    panel.dragController()->press(a, a->dragHandle()->mapToGlobal(QPoint(6, 6)));
    panel.dragController()->move(c->mapToGlobal(QPoint(c->width() / 2, 2)));
    QVERIFY(panel.dragController()->isDragging());

    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(&panel, &escape);

    QVERIFY(!panel.dragController()->isPressed());
    QVERIFY(!panel.isDraggingSection());
    QCOMPARE(panel.sectionOrder(), (QStringList { QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c") }));
    QVERIFY(!PanelLayoutStore::shared().sectionDetached(QStringLiteral("a")));
}

void ToolPanelTest::resettingTheLayoutRestoresTheDefaultSections()
{
    QWidget pane;
    pane.resize(1000, 760);
    pane.show();
    ToolPanel panel(&pane);
    panel.setHostId(QStringLiteral("test.host.reset"));
    panel.setLayoutId(QStringLiteral("test.host.reset"));
    panel.resize(340, 520);
    panel.show();
    addSection(panel, QStringLiteral("a"));
    addSection(panel, QStringLiteral("b"));
    addSection(panel, QStringLiteral("c"));
    QTest::qWait(30);

    // Tear a block off, fold another, hide a third and move the window away.
    ToolSection *a = panel.section(QStringLiteral("a"));
    const QPoint outside = panel.mapToGlobal(QPoint(-160, 200));
    panel.dragController()->press(a, a->dragHandle()->mapToGlobal(QPoint(6, 6)));
    panel.dragController()->move(outside);
    panel.dragController()->release(outside);
    QTest::qWait(20);
    QCOMPARE(pane.findChildren<ToolPanel *>().size(), 2);

    panel.section(QStringLiteral("b"))->setCollapsed(true);
    panel.setSectionVisible(QStringLiteral("c"), false);
    panel.beginDrag(QPoint(300, 200));
    panel.moveDrag(QPoint(220, 300));
    panel.endDrag();
    QVERIFY(!panel.isAtDefaultPosition());

    panel.resetLayout();
    QTest::qWait(20);

    QCOMPARE(pane.findChildren<ToolPanel *>().size(), 1);
    QCOMPARE(panel.sectionOrder(), (QStringList { QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c") }));
    QVERIFY(panel.isSectionVisible(QStringLiteral("a")));
    QVERIFY(!panel.section(QStringLiteral("a"))->isCollapsed());
    QVERIFY(!panel.section(QStringLiteral("b"))->isCollapsed());
    QVERIFY(panel.isSectionVisible(QStringLiteral("c")));
    QVERIFY(panel.isAtDefaultPosition());
    QVERIFY(!PanelLayoutStore::shared().hasPosition(QStringLiteral("test.host.reset")));
}

void ToolPanelTest::theStatusLineStaysAboveTheSections()
{
    ToolPanel panel;
    panel.resize(340, 500);
    panel.show();
    auto *status = new QLabel(QStringLiteral("Ready"));
    status->setObjectName(QStringLiteral("testStatus"));
    panel.setStatusWidget(status);
    auto *section = addSection(panel, QStringLiteral("page"));
    QTest::qWait(20);

    QCOMPARE(panel.statusWidget(), status);
    // The line is a strip under the title bar and above the scrolled sections,
    // so a short window keeps it and it never scrolls away.
    auto *strip = panel.findChild<QWidget *>(QStringLiteral("toolPanelStatus"));
    auto *scroller = panel.findChild<QWidget *>(QStringLiteral("toolPanelSections"));
    QVERIFY(strip != nullptr);
    QVERIFY(scroller != nullptr);
    QCOMPARE(status->parentWidget(), strip);
    QVERIFY(!strip->isHidden());
    QVERIFY(status->mapTo(&panel, QPoint(0, 0)).y() < scroller->mapTo(&panel, QPoint(0, 0)).y());
    Q_UNUSED(section);
}

void ToolPanelTest::aStatusUpdateKeepsTheHeightItDidNotRelease()
{
    // Given a window whose content is taller than the natural size it stops
    // at, so its height comes from what the scroll area is still missing,
    QWidget parent;
    parent.resize(1200, 1400);
    parent.show();
    ToolPanel panel(&parent);
    panel.setLayoutId(QStringLiteral("test.height"));
    panel.resize(340, 300);
    panel.show();
    for (int i = 0; i < 16; ++i) {
        addSection(panel, QStringLiteral("s%1").arg(i), 60);
    }
    auto *status = new QLabel(QStringLiteral("Ready"));
    panel.setStatusWidget(status);
    QTest::qWait(30);

    auto *scroller = panel.findChild<QScrollArea *>(QStringLiteral("toolPanelSections"));
    QVERIFY(scroller != nullptr);
    panel.ensureContentFits();
    const int missing = scroller->verticalScrollBar()->maximum();
    QVERIFY(missing > 0);
    panel.resize(panel.width(), panel.height() + missing);
    QTest::qWait(10);
    const int settled = panel.height();
    QVERIFY(settled > 820);

    // When a status update does not shorten the status line,
    // Then no height is given back: shrinking to the capped natural size and
    // growing again is the jump the reader saw while a book was measured.
    status->setText(QStringLiteral("Ready"));
    panel.shrinkToContent();
    QCOMPARE(panel.height(), settled);
}

void ToolPanelTest::theWindowTitleMovesTheWindowNotTheSections()
{
    QWidget parent;
    parent.resize(1000, 800);
    parent.show();
    ToolPanel panel(&parent);
    panel.setLayoutId(QStringLiteral("test.window"));
    panel.setTitle(QStringLiteral("Tools"));
    panel.resize(340, 500);
    panel.show();
    addSection(panel, QStringLiteral("page"));
    QTest::qWait(20);

    QCOMPARE(panel.title(), QStringLiteral("Tools"));

    const QPoint before = panel.pos();
    panel.beginDrag(QPoint(200, 120));
    // Down and to the left, with room on both axes.
    panel.moveDrag(QPoint(140, 220));
    panel.endDrag();
    QVERIFY(panel.pos() != before);
    QVERIFY(!panel.isAtDefaultPosition());
    QCOMPARE(panel.pos(), before + QPoint(-60, 100));
    QCOMPARE(panel.sectionOrder(), QStringList { QStringLiteral("page") });
}

void ToolPanelTest::theGearOpensTheSettingsSection()
{
    ToolPanel panel;
    addSection(panel, QStringLiteral("page"));
    auto *settings = addSection(panel, QStringLiteral("settings"));
    panel.setSettingsSection(QStringLiteral("settings"));
    panel.show();
    QTest::qWait(10);

    QToolButton *gear = panel.settingsButton();
    QVERIFY(gear != nullptr);
    QVERIFY(!gear->isHidden());
    QVERIFY(settings->isHidden());

    gear->click();
    QVERIFY(!settings->isHidden());
    QVERIFY(panel.isSectionVisible(QStringLiteral("settings")));

    settings->closeButton()->click();
    QVERIFY(settings->isHidden());
    QVERIFY(!gear->isChecked());
}

void ToolPanelTest::aPageKeyPressedOnAButtonReachesTheReader()
{
    KeyCatcher reader;
    reader.resize(800, 600);
    reader.show();
    ToolPanel panel(&reader);
    panel.resize(340, 500);
    panel.show();
    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    auto *button = new QPushButton(QStringLiteral("Turn"), content);
    layout->addWidget(button);
    auto *section = new ToolSection(QStringLiteral("page"));
    section->setContent(content);
    panel.addSection(section);
    QTest::qWait(20);

    button->setFocus();
    QKeyEvent right(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
    QApplication::sendEvent(button, &right);
    QCOMPARE(reader.keys, QList<int>({ Qt::Key_Right }));

    // Space is the button's own key and stays with it.
    QKeyEvent space(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
    QApplication::sendEvent(button, &space);
    QCOMPARE(reader.keys.size(), 1);
}

void ToolPanelTest::aFieldKeepsItsOwnKeys()
{
    KeyCatcher reader;
    reader.resize(800, 600);
    reader.show();
    ToolPanel panel(&reader);
    panel.resize(340, 500);
    panel.show();
    auto *section = new ToolSection(QStringLiteral("jump"));
    section->setContent(new QSpinBox);
    panel.addSection(section);
    QTest::qWait(20);

    auto *field = section->findChild<QSpinBox *>();
    QVERIFY(field != nullptr);
    field->setFocus();
    QKeyEvent up(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
    QApplication::sendEvent(field, &up);
    QVERIFY(reader.keys.isEmpty());
}

void ToolPanelTest::theWheelScrollsTheSectionOverAnUnfocusedField()
{
    KeyCatcher reader;
    reader.resize(900, 700);
    reader.show();
    ToolPanel panel(&reader);
    panel.resize(340, 320);
    panel.show();

    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    auto *field = new QSpinBox(content);
    field->setRange(0, 100);
    field->setValue(50);
    layout->addWidget(field);
    auto *filler = new QWidget(content);
    filler->setMinimumHeight(900);
    layout->addWidget(filler);
    auto *section = new ToolSection(QStringLiteral("scroll"));
    section->setContent(content);
    panel.addSection(section);
    QTest::qWait(30);

    auto *scroller = panel.findChild<QScrollArea *>(QStringLiteral("toolPanelSections"));
    QVERIFY(scroller != nullptr);
    QScrollBar *bar = scroller->verticalScrollBar();
    QVERIFY(bar != nullptr);
    QTRY_VERIFY(bar->maximum() > 0);

    const auto sendWheel = [](QWidget *target, int angleDeltaY) {
        const QPointF pos = target->rect().center();
        QWheelEvent event(pos, target->mapToGlobal(pos), QPoint(), QPoint(0, angleDeltaY),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(target, &event);
    };

    QApplication::setActiveWindow(&panel);
    panel.setFocus();
    QCoreApplication::processEvents();
    QVERIFY(!field->hasFocus());
    bar->setValue(0);
    const int before = field->value();
    sendWheel(field, -120);
    QCOMPARE(field->value(), before);
    QVERIFY(bar->value() > 0);

    field->setFocus();
    QTRY_VERIFY(field->hasFocus());
    bar->setValue(0);
    sendWheel(field, -120);
    QVERIFY(field->value() != before);
    QCOMPARE(bar->value(), 0);
}

void ToolPanelTest::theWindowGroundFollowsTheReaderTheme()
{
    ThemeManager &themes = ThemeManager::instance();
    const Theme original = themes.getCurrentTheme();

    Theme light;
    light.goToFlowWidget.flowBackgroundColor = QColor(0xF6, 0xF6, 0xF6);
    light.goToFlowWidget.flowTextColor = QColor(0x20, 0x20, 0x20);
    themes.setTheme(light);

    ToolPanel panel;
    QCOMPARE(panel.groundColor().lightness(), QColor(0xF6, 0xF6, 0xF6).lightness());
    QCOMPARE(panel.textColor(), QColor(0x20, 0x20, 0x20));

    // The window already built follows the change, not only the next one.
    Theme dark;
    dark.goToFlowWidget.flowBackgroundColor = QColor(0x28, 0x28, 0x28);
    dark.goToFlowWidget.flowTextColor = QColor(0xFF, 0xFF, 0xFF);
    themes.setTheme(dark);

    QCOMPARE(panel.groundColor().lightness(), QColor(0x28, 0x28, 0x28).lightness());
    QCOMPARE(panel.textColor(), QColor(0xFF, 0xFF, 0xFF));

    themes.setTheme(original);
}

void ToolPanelTest::theSectionGroundIsNotTheSystemPalette()
{
    // The reader can be dark while the desktop is light. The window must keep its
    // own ground instead of letting the section host fill the application palette.
    ThemeManager &themes = ThemeManager::instance();
    const Theme originalTheme = themes.getCurrentTheme();
    Theme dark;
    dark.goToFlowWidget.flowBackgroundColor = QColor(0x28, 0x28, 0x28);
    dark.goToFlowWidget.flowTextColor = QColor(0xFF, 0xFF, 0xFF);
    themes.setTheme(dark);

    const QPalette originalPalette = QApplication::palette();
    QPalette lightPalette = originalPalette;
    lightPalette.setColor(QPalette::Window, QColor(0xF0, 0xF0, 0xF0));
    lightPalette.setColor(QPalette::Base, QColor(0xFF, 0xFF, 0xFF));
    lightPalette.setColor(QPalette::WindowText, QColor(0x20, 0x20, 0x20));
    lightPalette.setColor(QPalette::Text, QColor(0x20, 0x20, 0x20));
    QApplication::setPalette(lightPalette);

    ToolPanel panel;
    panel.setFadeEnabled(false);
    panel.resize(320, 460);
    addSection(panel, QStringLiteral("page"), 40);
    panel.show();
    QTest::qWait(30);

    // Paint over a dark page: below the section the host is empty, so the pixel
    // there is the window's ground, not a block of its own.
    QImage image(panel.size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(QColor(20, 20, 20));
    panel.render(&image);
    const QColor pixel = image.pixelColor(8, panel.height() - 60);

    QApplication::setPalette(originalPalette);
    themes.setTheme(originalTheme);

    QVERIFY2(pixel.lightness() < 80,
             qPrintable(QStringLiteral("the section host painted %1").arg(pixel.name())));
}

void ToolPanelTest::theToolWindowColoursStayReadableOnEveryTheme()
{
    ThemeManager &themes = ThemeManager::instance();
    const Theme original = themes.getCurrentTheme();

    Theme light;
    light.goToFlowWidget.flowBackgroundColor = QColor(0xF6, 0xF6, 0xF6);
    light.goToFlowWidget.flowTextColor = QColor(0x20, 0x20, 0x20);
    themes.setTheme(light);
    ToolPanel lightPanel;

    Theme dark;
    dark.goToFlowWidget.flowBackgroundColor = QColor(0x28, 0x28, 0x28);
    dark.goToFlowWidget.flowTextColor = QColor(0xFF, 0xFF, 0xFF);
    themes.setTheme(dark);
    ToolPanel darkPanel;

    const QList<QColor> pages = { QColor(255, 255, 255), QColor(20, 20, 20) };
    for (const QColor &page : pages) {
        const QColor lightGround = compositedOver(lightPanel.groundColor(), page);
        QVERIFY2(contrastRatio(lightPanel.textColor(), lightGround) > 4.5, "light title text");
        QVERIFY2(contrastRatio(compositedOver(lightPanel.mutedColor(), lightGround), lightGround) > 4.5,
                 "light muted text");

        const QColor darkGround = compositedOver(darkPanel.groundColor(), page);
        QVERIFY2(contrastRatio(darkPanel.textColor(), darkGround) > 4.5, "dark title text");
        QVERIFY2(contrastRatio(compositedOver(darkPanel.mutedColor(), darkGround), darkGround) > 4.5,
                 "dark muted text");
    }

    themes.setTheme(original);
}

void ToolPanelTest::cleanupTestCase()
{
    delete testSettings;
    testSettings = nullptr;
}

QTEST_MAIN(ToolPanelTest)
#include "main.moc"
