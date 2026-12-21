#include "configuration.h"
#include "panels/panel_layout_store.h"
#include "panels/tool_panel.h"
#include "panels/tool_section.h"
#include "webtoon/webtoon_tools.h"
#include "webtoon/webtoon_wait.h"

#include <QApplication>
#include <QCheckBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScopeGuard>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QVBoxLayout>

using YACReader::Panels::PanelLayoutStore;
using YACReader::Panels::ToolPanel;
using YACReader::Panels::ToolSection;

namespace {

QSettings *testSettings = nullptr;

QString labelText(QWidget &root, const QString &name)
{
    auto *label = root.findChild<QLabel *>(name);
    return label != nullptr ? label->text() : QString();
}

QPushButton *button(QWidget &root, const QString &name)
{
    return root.findChild<QPushButton *>(name);
}

// The two lines a tool tile paints: its name and the key that runs it.
QString nameText(QWidget &root, const QString &name)
{
    return labelText(root, name + QStringLiteral("Name"));
}

QString keyText(QWidget &root, const QString &name)
{
    return labelText(root, name + QStringLiteral("Key"));
}

// The tools as the reader builds them: one window, one flat surface of rows and
// the settings behind the gear.
struct Tools {
    ToolPanel panel;
    WebtoonTools tools;

    Tools()
    {
        panel.setLayoutId(QStringLiteral("webtoon"));
        panel.setHostId(QStringLiteral("webtoon"));
        tools.build(&panel);
    }
};

} // namespace

class WebtoonSectionsTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void init();
    void theToolsAreGroupedInReadingOrder();
    void theWindowIsAsLargeAsItsContentNeeds();
    void everyControlCanTakeTheKeyboard();
    void theGearOpensTheSettingsSection();
    void theCutNavigationSwitchesStartTickedAndAreKept();
    void theStatusLineIsPinnedAboveTheContent();
    void theWaitExplanationNamesOnlyWhatWasDetected();
    void theWaitExplanationFillsTheStatusBlockOnlyWhileItApplies();
    void eachGroupHoldsTwoColumns();
    void theGroupsStartExpanded();
    void aFoldedGroupGivesItsRoomBack();
    void theResetButtonPutsThePageUpright();
    void theHistoryGroupHoldsUndoAndTheSteps();
    void theLayerLineShowsTheDirtyState();
    void theUndoPairFollowsTheActiveHistory();
    void onlyThePageActionsThatCanActAreShown();
    void theUnjoinButtonHasOneName();
    void theLocationLineNamesEachBand();
    void aNewRowGrowsTheWindow();
    void theRestoreButtonAppearsOnlyWhenSomethingIsHidden();
    void theSessionReplacesTheBrowsingRows();
    void theManualCutAndTheWholePageSwitches();
    void theManualCutButtonNamesItsKey();
    void theToolsNameTheKeysThatRunThem();
    void everyTilePrintsItsNameAndKeyOnlyThroughItsLabels();
    void thePreviewFollowsTheReader();
    void theHelpIsAtTheBottomAndStartsClosed();
    void thePageRowJoinsAndSteps();
    void theViewRowChoosesTheSourceOrTheSlicedPage();
    void theResetButtonRestoresTheDefaultPlace();
    void cleanupTestCase();
};

void WebtoonSectionsTest::initTestCase()
{
    static QTemporaryDir dir;
    QVERIFY(dir.isValid());
    testSettings = new QSettings(dir.filePath(QStringLiteral("YACReader.ini")), QSettings::IniFormat);
    Configuration::getConfiguration().load(testSettings);
}

void WebtoonSectionsTest::init()
{
    PanelLayoutStore::shared().reset();
}

void WebtoonSectionsTest::theToolsAreGroupedInReadingOrder()
{
    // Given the tools of a webtoon,
    // When the window is built,
    // Then the actions are groups of one kind each, in the order the reader
    // reads them: join, cut, view, turn, page; the history and the help follow
    // at the bottom.
    Tools built;
    ToolPanel &panel = built.panel;

    auto *content = panel.findChild<QWidget *>(QStringLiteral("webtoonToolsContent"));
    QVERIFY(content != nullptr);
    QCOMPARE(panel.contentWidget(), content);
    QVERIFY(!content->isHidden());

    QCOMPARE(panel.sectionCount(), 1);
    QVERIFY(panel.section(QStringLiteral("webtoon.settings")) == built.tools.settingsSection());
    QVERIFY(built.tools.settingsSection()->isHidden());

    const QStringList order { QStringLiteral("webtoonJoinGroup"), QStringLiteral("webtoonCutGroup"),
                              QStringLiteral("webtoonViewGroup"), QStringLiteral("webtoonTurnGroup"),
                              QStringLiteral("webtoonPageGroup"), QStringLiteral("webtoonHistoryGroup"),
                              QStringLiteral("webtoonHelpGroup") };
    auto *column = qobject_cast<QVBoxLayout *>(content->layout());
    QVERIFY(column != nullptr);
    int previous = -1;
    for (const QString &name : order) {
        auto *group = panel.findChild<QWidget *>(name);
        QVERIFY2(group != nullptr, qPrintable(name));
        QVERIFY2(content->isAncestorOf(group), qPrintable(name));
        const int index = column->indexOf(group);
        QVERIFY2(index >= 0, qPrintable(name));
        QVERIFY2(index > previous, qPrintable(name));
        previous = index;
    }
    QVERIFY(panel.findChild<QPushButton *>(QStringLiteral("webtoonRotateLeft")) != nullptr);
    QVERIFY(panel.findChild<QPushButton *>(QStringLiteral("webtoonDrawLine")) != nullptr);
    QVERIFY(panel.findChild<QPushButton *>(QStringLiteral("webtoonViewSource")) != nullptr);
    QVERIFY(panel.findChild<QListWidget *>(QStringLiteral("webtoonHistoryList")) != nullptr);
}

void WebtoonSectionsTest::theWindowIsAsLargeAsItsContentNeeds()
{
    // Given the compact rows, when the window opens, then it is as tall as the
    // rows it has, not as tall as the stack of blocks it replaced.
    QWidget parent;
    parent.resize(1200, 900);
    parent.show();
    Tools built;
    built.panel.setParent(&parent);
    built.panel.restoreSize();
    built.panel.show();
    QTest::qWait(20);

    QVERIFY(built.panel.minimumSize().width() >= 240);
    QVERIFY(built.panel.width() >= built.panel.minimumSize().width());
    QVERIFY(built.panel.height() >= built.panel.minimumSize().height());
    QVERIFY2(built.panel.height() <= 780, qPrintable(QString::number(built.panel.height())));
    QVERIFY(built.panel.height() <= parent.height() * 85 / 100);
    QVERIFY(built.panel.width() <= parent.width() / 2);
}

void WebtoonSectionsTest::everyControlCanTakeTheKeyboard()
{
    Tools built;
    QCOMPARE(built.panel.focusPolicy(), Qt::StrongFocus);
    const QList<QPushButton *> buttons = built.panel.findChildren<QPushButton *>();
    QVERIFY(!buttons.isEmpty());
    for (QPushButton *control : buttons) {
        QVERIFY2(control->focusPolicy() != Qt::NoFocus, qPrintable(control->objectName()));
    }
}

void WebtoonSectionsTest::theGearOpensTheSettingsSection()
{
    Tools built;
    built.panel.show();
    QTest::qWait(10);

    QToolButton *gear = built.panel.settingsButton();
    QVERIFY(gear != nullptr);
    QVERIFY(!gear->isHidden());
    QVERIFY(built.tools.settingsSection()->isHidden());

    gear->click();
    QVERIFY(!built.tools.settingsSection()->isHidden());
    QVERIFY(gear->isChecked());

    // Closing the block is the same choice as unchecking the gear.
    built.tools.settingsSection()->closeButton()->click();
    QVERIFY(built.tools.settingsSection()->isHidden());
    QVERIFY(!gear->isChecked());
}

void WebtoonSectionsTest::theCutNavigationSwitchesStartTickedAndAreKept()
{
    // Given the settings behind the gear,
    // When the manual cut is not open yet,
    // Then the two gestures that position the page start out unable to turn it,
    // and their switches write the choice the next session reads.
    Tools built;
    auto *wheel = built.panel.findChild<QCheckBox *>(QStringLiteral("webtoonCutWheelScrollOnly"));
    auto *arrows = built.panel.findChild<QCheckBox *>(QStringLiteral("webtoonCutArrowsScrollOnly"));
    QVERIFY(wheel != nullptr);
    QVERIFY(arrows != nullptr);
    QVERIFY(built.tools.settingsSection()->isAncestorOf(wheel));
    QVERIFY(built.tools.settingsSection()->isAncestorOf(arrows));
    QVERIFY(wheel->isChecked());
    QVERIFY(arrows->isChecked());
    QVERIFY(Configuration::getConfiguration().getWebtoonCutWheelScrollsOnly());
    QVERIFY(Configuration::getConfiguration().getWebtoonCutArrowsScrollOnly());
    const bool wheelBefore = Configuration::getConfiguration().getWebtoonCutWheelScrollsOnly();
    const bool arrowsBefore = Configuration::getConfiguration().getWebtoonCutArrowsScrollOnly();
    const auto restoreSettings = qScopeGuard([&] {
        Configuration::getConfiguration().setWebtoonCutWheelScrollsOnly(wheelBefore);
        Configuration::getConfiguration().setWebtoonCutArrowsScrollOnly(arrowsBefore);
    });

    wheel->click();
    QVERIFY(!wheel->isChecked());
    QVERIFY(!Configuration::getConfiguration().getWebtoonCutWheelScrollsOnly());
    arrows->click();
    QVERIFY(!arrows->isChecked());
    QVERIFY(!Configuration::getConfiguration().getWebtoonCutArrowsScrollOnly());

    // The next window reads the same choice, so the switches are settings, not
    // session state.
    Tools again;
    auto *wheelAgain = again.panel.findChild<QCheckBox *>(QStringLiteral("webtoonCutWheelScrollOnly"));
    auto *arrowsAgain = again.panel.findChild<QCheckBox *>(QStringLiteral("webtoonCutArrowsScrollOnly"));
    QVERIFY(wheelAgain != nullptr);
    QVERIFY(arrowsAgain != nullptr);
    QVERIFY(!wheelAgain->isChecked());
    QVERIFY(!arrowsAgain->isChecked());
}

void WebtoonSectionsTest::theStatusLineIsPinnedAboveTheContent()
{
    Tools built;
    built.panel.resize(built.panel.minimumSize());
    built.panel.show();
    QTest::qWait(20);

    auto *infoBar = built.panel.findChild<QWidget *>(QStringLiteral("webtoonInfoBar"));
    QVERIFY(infoBar != nullptr);
    QCOMPARE(built.panel.statusWidget(), infoBar);
    QVERIFY(!infoBar->isHidden());
    // It is a strip of its own above the scrolled content: a short window keeps
    // the state of the book on screen.
    auto *strip = built.panel.findChild<QWidget *>(QStringLiteral("toolPanelStatus"));
    auto *scroller = built.panel.findChild<QWidget *>(QStringLiteral("toolPanelSections"));
    QVERIFY(strip != nullptr);
    QVERIFY(scroller != nullptr);
    QVERIFY(strip->isAncestorOf(infoBar));
    QVERIFY(!scroller->isAncestorOf(infoBar));
    QVERIFY(infoBar->mapTo(&built.panel, QPoint(0, 0)).y() < scroller->mapTo(&built.panel, QPoint(0, 0)).y());
}

void WebtoonSectionsTest::eachGroupHoldsTwoColumns()
{
    // Given a group of actions,
    // When it is laid out,
    // Then its controls sit in at most two columns, and a group with more than
    // one action uses both: a label keeps its word instead of shrinking to fit a
    // single row.
    Tools built;
    built.panel.resize(QSize(420, 760));
    built.panel.show();
    QTest::qWait(20);

    for (const QString &bodyName : { QStringLiteral("webtoonNavRow"), QStringLiteral("webtoonOrientationRow"),
                                     QStringLiteral("webtoonJoinRow"), QStringLiteral("webtoonCutRow"),
                                     QStringLiteral("webtoonViewRow") }) {
        auto *body = built.panel.findChild<QWidget *>(bodyName);
        QVERIFY2(body != nullptr, qPrintable(bodyName));
        auto *grid = qobject_cast<QGridLayout *>(body->layout());
        QVERIFY2(grid != nullptr, qPrintable(bodyName));
        QVERIFY2(grid->columnCount() <= 2, qPrintable(bodyName));

        QSet<int> columns;
        int visible = 0;
        for (int index = 0; index < grid->count(); ++index) {
            QWidget *control = grid->itemAt(index)->widget();
            if (control == nullptr || control->isHidden()) {
                continue;
            }
            int row = -1;
            int column = -1;
            int rowSpan = 1;
            int columnSpan = 1;
            grid->getItemPosition(index, &row, &column, &rowSpan, &columnSpan);
            QVERIFY2(column >= 0 && column <= 1, qPrintable(bodyName));
            columns.insert(column);
            ++visible;
        }
        QVERIFY2(visible >= 1, qPrintable(bodyName));
        if (visible > 1) {
            QVERIFY2(columns.size() == 2, qPrintable(bodyName));
        }
    }
}

void WebtoonSectionsTest::theLayerLineShowsTheDirtyState()
{
    Tools built;
    auto *label = built.panel.findChild<QLabel *>(QStringLiteral("webtoonLayers"));
    QVERIFY(label != nullptr);
    QVERIFY(label->isHidden());

    built.tools.setUserLayer(3, 2, true);
    QVERIFY(!label->isHidden());
    QVERIFY(labelText(built.panel, QStringLiteral("webtoonLayers")).contains(QStringLiteral("3 cuts")));
    QVERIFY(labelText(built.panel, QStringLiteral("webtoonLayers")).contains(QStringLiteral("2 removed")));
    QVERIFY(labelText(built.panel, QStringLiteral("webtoonLayers")).contains(QStringLiteral("Unsaved changes")));

    built.tools.setUserLayer(0, 0, false);
    QVERIFY(label->isHidden());
}

void WebtoonSectionsTest::theUndoPairFollowsTheActiveHistory()
{
    // Given no step to walk, then neither the pair nor the list is on screen.
    Tools built;
    auto *undo = button(built.panel, QStringLiteral("webtoonUndo"));
    auto *redo = button(built.panel, QStringLiteral("webtoonRedo"));
    auto *list = built.panel.findChild<QListWidget *>(QStringLiteral("webtoonHistoryList"));
    QVERIFY(undo != nullptr);
    QVERIFY(redo != nullptr);
    QVERIFY(list != nullptr);

    built.tools.setHistory({ QStringLiteral("Opened") }, 0);
    QVERIFY(undo->isHidden());
    QVERIFY(redo->isHidden());
    QVERIFY(list->isHidden());

    // At the last step undo is possible and redo is not; the list names both.
    built.tools.setHistory({ QStringLiteral("Opened"), QStringLiteral("Join below") }, 1);
    QVERIFY(!undo->isHidden());
    QVERIFY(!redo->isHidden());
    QVERIFY(undo->isEnabled());
    QVERIFY(!redo->isEnabled());
    QVERIFY(!list->isHidden());
    QCOMPARE(list->count(), 2);
    QCOMPARE(list->currentRow(), 1);

    // Back at the first step the other way round.
    built.tools.setHistory({ QStringLiteral("Opened"), QStringLiteral("Join below") }, 0);
    QVERIFY(!undo->isEnabled());
    QVERIFY(redo->isEnabled());

    // The one pair follows whichever history is active: a session does not grow a
    // second one.
    built.tools.setHistory({ QStringLiteral("Opened"), QStringLiteral("Join below") }, 1);
    built.tools.setDrawingActive(true);
    QVERIFY(!undo->isHidden());
    QSignalSpy undoSpy(&built.tools, &WebtoonTools::undoRequested);
    undo->click();
    QCOMPARE(undoSpy.count(), 1);

    QSignalSpy stepSpy(&built.tools, &WebtoonTools::historyStepRequested);
    emit list->itemClicked(list->item(0));
    QCOMPARE(stepSpy.count(), 1);
    QCOMPARE(stepSpy.first().at(0).toInt(), 0);
}

void WebtoonSectionsTest::onlyThePageActionsThatCanActAreShown()
{
    // Given a page with no page above it and nothing joined to it,
    // Then the join row is not on screen at all.
    Tools built;
    auto *row = built.panel.findChild<QWidget *>(QStringLiteral("webtoonJoinRow"));
    auto *previous = button(built.panel, QStringLiteral("webtoonJoinPrevious"));
    auto *next = button(built.panel, QStringLiteral("webtoonJoinNext"));
    auto *unjoin = button(built.panel, QStringLiteral("webtoonUnjoin"));
    QVERIFY(row != nullptr);

    built.tools.setPageActions(false, false);
    built.tools.setUnjoinAction(WebtoonTools::UnjoinAction::None);
    QVERIFY(row->isHidden());

    // A page that can join above shows only that direction.
    built.tools.setPageActions(true, false);
    QVERIFY(!row->isHidden());
    QVERIFY(!previous->isHidden());
    QVERIFY(next->isHidden());
    QVERIFY(unjoin->isHidden());

    QSignalSpy joinSpy(&built.tools, &WebtoonTools::joinWithPreviousRequested);
    previous->click();
    QCOMPARE(joinSpy.count(), 1);

    // A joined page offers the way back, and the page below.
    built.tools.setPageActions(false, true);
    built.tools.setUnjoinAction(WebtoonTools::UnjoinAction::Manual);
    QVERIFY(previous->isHidden());
    QVERIFY(!next->isHidden());
    QVERIFY(!unjoin->isHidden());
    QSignalSpy unjoinSpy(&built.tools, &WebtoonTools::unjoinRequested);
    unjoin->click();
    QCOMPARE(unjoinSpy.count(), 1);
}

void WebtoonSectionsTest::theUnjoinButtonHasOneName()
{
    // Given one button for taking a page apart,
    // When the page was joined by the reader, by a machine seam or by a machine
    // fold,
    // Then it always reads `Cancel the join` and always asks for the same action,
    // and it is gone on a page that is not joined at all.
    Tools built;
    auto *unjoin = button(built.panel, QStringLiteral("webtoonUnjoin"));
    auto *row = built.panel.findChild<QWidget *>(QStringLiteral("webtoonJoinRow"));
    QVERIFY(unjoin != nullptr);
    QVERIFY(row != nullptr);

    built.tools.setPageActions(false, false);
    built.tools.setUnjoinAction(WebtoonTools::UnjoinAction::None);
    QVERIFY(unjoin->isHidden());
    QVERIFY(row->isHidden());

    int clicks = 0;
    for (WebtoonTools::UnjoinAction action : { WebtoonTools::UnjoinAction::Manual, WebtoonTools::UnjoinAction::Automatic,
                                               WebtoonTools::UnjoinAction::Fold }) {
        built.tools.setUnjoinAction(action);
        QVERIFY(!unjoin->isHidden());
        QVERIFY(!row->isHidden());
        QCOMPARE(nameText(built.panel, QStringLiteral("webtoonUnjoin")), QStringLiteral("Cancel the join"));
        QSignalSpy spy(&built.tools, &WebtoonTools::unjoinRequested);
        unjoin->click();
        QCOMPARE(spy.count(), 1);
        ++clicks;
    }
    QCOMPARE(clicks, 3);

    built.tools.setUnjoinAction(WebtoonTools::UnjoinAction::None);
    QVERIFY(unjoin->isHidden());
    QVERIFY(row->isHidden());
}

void WebtoonSectionsTest::theLocationLineNamesEachBand()
{
    // Given the line under the page count,
    // When a page holds two drawings of one file page, or bands from either side
    // of a file boundary,
    // Then the first says two drawings and the second says a join: the first
    // saying "joined across" is what sent a reader looking for a join to undo.
    Tools built;
    auto *location = built.panel.findChild<QLabel *>(QStringLiteral("webtoonLocation"));
    QVERIFY(location != nullptr);

    built.tools.setLocation({ Webtoon::Slice { 0, 6702, 8757 }, Webtoon::Slice { 0, 8902, 9069 } },
                            Webtoon::CutRule::Gap);
    QVERIFY(location->text().contains(QStringLiteral("2 drawings on this page")));
    QVERIFY(!location->text().contains(QStringLiteral("joined across")));

    built.tools.setLocation({ Webtoon::Slice { 0, 6702, 8757 }, Webtoon::Slice { 1, 0, 905 } },
                            Webtoon::CutRule::Seam);
    QVERIFY(location->text().contains(QStringLiteral("joined across 2 file pages")));
    QVERIFY(!location->text().contains(QStringLiteral("drawings on this page")));

    built.tools.setLocation(QVector<Webtoon::Slice>(), Webtoon::CutRule::Start);
    QVERIFY(location->text().contains(QStringLiteral("Not cut yet")));
}

void WebtoonSectionsTest::aNewRowGrowsTheWindow()
{
    // Given a window the height of the rows it started with,
    // When a join becomes available,
    // Then the window grows so the whole surface stays on screen without a scroll.
    Tools built;
    built.panel.resize(380, 220);
    built.panel.show();
    QTest::qWait(20);
    built.tools.setPageActions(false, false);
    QTest::qWait(10);

    auto *scroller = built.panel.findChild<QScrollArea *>(QStringLiteral("toolPanelSections"));
    QVERIFY(scroller != nullptr);
    QCOMPARE(scroller->verticalScrollBar()->maximum(), 0);

    built.tools.setPageActions(true, true);
    QTest::qWait(30);
    auto *row = built.panel.findChild<QWidget *>(QStringLiteral("webtoonJoinRow"));
    QVERIFY(row != nullptr);
    QVERIFY(!row->isHidden());
    QVERIFY(built.panel.height() > 220);
    QCOMPARE(scroller->verticalScrollBar()->maximum(), 0);
}

void WebtoonSectionsTest::theRestoreButtonAppearsOnlyWhenSomethingIsHidden()
{
    Tools built;
    auto *restore = button(built.panel, QStringLiteral("webtoonRestoreBands"));
    QVERIFY(restore != nullptr);

    built.tools.setRestoreAvailable(false);
    QVERIFY(restore->isHidden());

    built.tools.setRestoreAvailable(true);
    QVERIFY(!restore->isHidden());
    QSignalSpy restoreSpy(&built.tools, &WebtoonTools::showWholePageRequested);
    restore->click();
    QCOMPARE(restoreSpy.count(), 1);
}

void WebtoonSectionsTest::theSessionReplacesTheBrowsingRows()
{
    // Given the manual cut is open,
    // Then stepping, joining and turning are not offered (a session edits one
    // frozen page) and saving is, in the row the browsing cut controls had.
    Tools built;
    auto *nav = built.panel.findChild<QWidget *>(QStringLiteral("webtoonNavRow"));
    auto *orientation = built.panel.findChild<QWidget *>(QStringLiteral("webtoonOrientationRow"));
    auto *cutRow = built.panel.findChild<QWidget *>(QStringLiteral("webtoonCutRow"));
    auto *sessionRow = built.panel.findChild<QWidget *>(QStringLiteral("webtoonSessionRow"));
    auto *save = button(built.panel, QStringLiteral("webtoonSave"));
    auto *saveExit = button(built.panel, QStringLiteral("webtoonSaveExit"));
    auto *cancel = button(built.panel, QStringLiteral("webtoonCancelExit"));
    QVERIFY(sessionRow != nullptr);
    QVERIFY(sessionRow->isHidden());
    QVERIFY(save != nullptr);
    QVERIFY(saveExit != nullptr);
    QVERIFY(cancel != nullptr);

    built.tools.setDrawingActive(true);
    QVERIFY(built.tools.isDrawingActive());
    QVERIFY(nav->isHidden());
    QVERIFY(orientation->isHidden());
    QVERIFY(cutRow->isHidden());
    QVERIFY(!sessionRow->isHidden());
    QVERIFY(!save->isHidden());
    QCOMPARE(nameText(built.panel, QStringLiteral("webtoonSave")), QStringLiteral("Save and stay"));

    QSignalSpy saveSpy(&built.tools, &WebtoonTools::saveRequested);
    QSignalSpy exitSpy(&built.tools, &WebtoonTools::saveExitRequested);
    QSignalSpy cancelSpy(&built.tools, &WebtoonTools::cancelExitRequested);
    built.tools.setUserLayer(1, 0, true);
    QVERIFY(save->isEnabled());
    save->click();
    QCOMPARE(saveSpy.count(), 1);
    saveExit->click();
    QCOMPARE(exitSpy.count(), 1);
    cancel->click();
    QCOMPARE(cancelSpy.count(), 1);

    // A clean session has nothing to stay for; leaving is still offered.
    built.tools.setUserLayer(1, 0, false);
    QVERIFY(!save->isEnabled());
    QVERIFY(saveExit->isEnabled());

    built.tools.setDrawingActive(false);
    QVERIFY(!nav->isHidden());
    QVERIFY(!orientation->isHidden());
    QVERIFY(!cutRow->isHidden());
    QVERIFY(sessionRow->isHidden());
}

void WebtoonSectionsTest::theManualCutAndTheWholePageSwitches()
{
    Tools built;

    QVERIFY(built.panel.findChild<QAbstractButton *>(QStringLiteral("webtoonBoxCut")) == nullptr);
    auto *cut = button(built.panel, QStringLiteral("webtoonDrawLine"));
    QVERIFY(cut != nullptr);
    QVERIFY(nameText(built.panel, QStringLiteral("webtoonDrawLine")).contains(QStringLiteral("Manual cut")));
    QVERIFY(cut->isCheckable());

    auto *whole = button(built.panel, QStringLiteral("webtoonShowWholePage"));
    QVERIFY(whole != nullptr);
    QVERIFY(whole->isCheckable());
    QSignalSpy wholeSpy(&built.tools, &WebtoonTools::manualWholePageToggled);
    whole->setChecked(true);
    QCOMPARE(wholeSpy.count(), 1);
    QCOMPARE(wholeSpy.first().at(0).toBool(), true);

    // The window holds no state of its own: the reader's view names the label.
    built.tools.setWholePage(true);
    QVERIFY(built.tools.isWholePage());
    QCOMPARE(nameText(built.panel, QStringLiteral("webtoonShowWholePage")), QStringLiteral("Current cut"));
    built.tools.setWholePage(false);
    QVERIFY(!built.tools.isWholePage());
    QCOMPARE(nameText(built.panel, QStringLiteral("webtoonShowWholePage")), QStringLiteral("Whole page"));
}

void WebtoonSectionsTest::theManualCutButtonNamesItsKey()
{
    // W122: the panel does not own the manual cut key, it only shows the one the
    // window pushes: the button's tooltip and the help follow it, and an empty
    // key takes it back without losing the tooltip's own sentence.
    Tools built;

    auto *cut = button(built.panel, QStringLiteral("webtoonDrawLine"));
    QVERIFY(cut != nullptr);
    const QString tip = cut->toolTip();
    QVERIFY(!tip.isEmpty());

    auto *help = built.panel.findChild<QLabel *>(QStringLiteral("webtoonHelp"));
    QVERIFY(help != nullptr);
    const QString helpBase = help->text();

    built.tools.setManualCutKey(QStringLiteral("Shift+X"));
    QVERIFY(cut->toolTip().contains(QStringLiteral("Shift+X")));
    QVERIFY(cut->toolTip().startsWith(tip));
    QVERIFY(help->text().contains(QStringLiteral("Shift+X")));
    QVERIFY(help->text().startsWith(helpBase));
    QCOMPARE(keyText(built.panel, QStringLiteral("webtoonDrawLine")), QStringLiteral("Shift+X"));

    built.tools.setManualCutKey(QStringLiteral("Ctrl+Alt+K"));
    QVERIFY(cut->toolTip().contains(QStringLiteral("Ctrl+Alt+K")));
    QVERIFY(!cut->toolTip().contains(QStringLiteral("Shift+X")));
    QVERIFY(help->text().contains(QStringLiteral("Ctrl+Alt+K")));
    QVERIFY(!help->text().contains(QStringLiteral("Shift+X")));
    QCOMPARE(keyText(built.panel, QStringLiteral("webtoonDrawLine")), QStringLiteral("Ctrl+Alt+K"));

    built.tools.setManualCutKey(QString());
    QCOMPARE(cut->toolTip(), tip);
    QCOMPARE(help->text(), helpBase);
    QVERIFY(keyText(built.panel, QStringLiteral("webtoonDrawLine")).isEmpty());
}

void WebtoonSectionsTest::theToolsNameTheKeysThatRunThem()
{
    // W123: a tool with a key prints it under its name, like the comparison's
    // tiles. The panel owns no key: it prints the map the window pushes, an id
    // that is missing stays an empty line, and a rebind replaces the text.
    Tools built;

    // Nothing pushed yet: every key line is empty, not "unbound".
    QVERIFY(keyText(built.panel, QStringLiteral("webtoonUndo")).isEmpty());
    QVERIFY(!nameText(built.panel, QStringLiteral("webtoonUndo")).isEmpty());

    QHash<QString, QString> keys;
    keys.insert(QStringLiteral("webtoonUndo"), QStringLiteral("Ctrl+Z"));
    keys.insert(QStringLiteral("webtoonRedo"), QStringLiteral("Ctrl+Shift+Z"));
    keys.insert(QStringLiteral("webtoonSave"), QStringLiteral("Ctrl+S"));
    keys.insert(QStringLiteral("webtoonDrawLine"), QStringLiteral("Shift+X"));
    built.tools.setKeyHints(keys);

    QCOMPARE(keyText(built.panel, QStringLiteral("webtoonUndo")), QStringLiteral("Ctrl+Z"));
    QCOMPARE(keyText(built.panel, QStringLiteral("webtoonRedo")), QStringLiteral("Ctrl+Shift+Z"));
    QCOMPARE(keyText(built.panel, QStringLiteral("webtoonSave")), QStringLiteral("Ctrl+S"));
    QCOMPARE(keyText(built.panel, QStringLiteral("webtoonDrawLine")), QStringLiteral("Shift+X"));
    // A tool without a key keeps an empty second line of the same height, so the
    // tiles of its row stay level.
    auto *wholeKey = built.panel.findChild<QLabel *>(QStringLiteral("webtoonShowWholePageKey"));
    QVERIFY(wholeKey != nullptr);
    QVERIFY(wholeKey->text().isEmpty());
    QVERIFY(wholeKey->minimumHeight() > 0);

    // The same key the tooltip and the help show, from the same push.
    auto *cut = button(built.panel, QStringLiteral("webtoonDrawLine"));
    QVERIFY(cut != nullptr);
    QVERIFY(cut->toolTip().contains(QStringLiteral("Shift+X")));

    // A rebind is shown at once, and an empty map takes every key back.
    keys.insert(QStringLiteral("webtoonUndo"), QStringLiteral("Ctrl+Alt+U"));
    built.tools.setKeyHints(keys);
    QCOMPARE(keyText(built.panel, QStringLiteral("webtoonUndo")), QStringLiteral("Ctrl+Alt+U"));

    built.tools.setKeyHints({ });
    QVERIFY(keyText(built.panel, QStringLiteral("webtoonUndo")).isEmpty());
    QVERIFY(keyText(built.panel, QStringLiteral("webtoonDrawLine")).isEmpty());
}

void WebtoonSectionsTest::everyTilePrintsItsNameAndKeyOnlyThroughItsLabels()
{
    // X38: a tile is a pair of labels. A text set on the button itself is
    // painted a second time over them, which is the double name the reader saw.
    Tools built;
    int tiles = 0;
    for (QPushButton *control : built.panel.findChildren<QPushButton *>()) {
        if (!control->property("keyedTile").toBool()) {
            continue;
        }
        ++tiles;
        QVERIFY2(control->text().isEmpty(), qPrintable(control->objectName()));
        QVERIFY2(control->findChild<QLabel *>(control->objectName() + QStringLiteral("Name")) != nullptr,
                 qPrintable(control->objectName()));
        QVERIFY2(control->findChild<QLabel *>(control->objectName() + QStringLiteral("Key")) != nullptr,
                 qPrintable(control->objectName()));
    }
    QVERIFY(tiles > 0);

    // Whichever kind of join is offered, the name comes from the label alone.
    built.tools.setUnjoinAction(WebtoonTools::UnjoinAction::Automatic);
    auto *unjoin = button(built.panel, QStringLiteral("webtoonUnjoin"));
    QVERIFY(unjoin != nullptr);
    QVERIFY(!unjoin->isHidden());
    QVERIFY(unjoin->text().isEmpty());
    QCOMPARE(nameText(built.panel, QStringLiteral("webtoonUnjoin")), QStringLiteral("Cancel the join"));
}

void WebtoonSectionsTest::thePreviewFollowsTheReader()
{
    Tools built;

    auto *preview = button(built.panel, QStringLiteral("webtoonPreviewCut"));
    QVERIFY(preview != nullptr);
    QVERIFY(preview->isCheckable());
    QCOMPARE(nameText(built.panel, QStringLiteral("webtoonPreviewCut")), QStringLiteral("Preview"));

    QSignalSpy previewSpy(&built.tools, &WebtoonTools::previewToggled);
    preview->setChecked(true);
    QCOMPARE(previewSpy.count(), 1);
    QCOMPARE(previewSpy.first().at(0).toBool(), true);

    built.tools.setPreview(true);
    QVERIFY(built.tools.isPreview());
    QCOMPARE(nameText(built.panel, QStringLiteral("webtoonPreviewCut")), QStringLiteral("Back to page"));
    built.tools.setPreview(false);
    QVERIFY(!built.tools.isPreview());
    QCOMPARE(nameText(built.panel, QStringLiteral("webtoonPreviewCut")), QStringLiteral("Preview"));
}

void WebtoonSectionsTest::theHelpIsAtTheBottomAndStartsClosed()
{
    // Given the tools, when the window is built, then the help is the last group
    // of the surface, not a block behind the gear, and it starts closed (X32).
    Tools built;
    auto *content = built.panel.findChild<QWidget *>(QStringLiteral("webtoonToolsContent"));
    QVERIFY(content != nullptr);
    auto *help = built.panel.findChild<QLabel *>(QStringLiteral("webtoonHelp"));
    QVERIFY(help != nullptr);
    QVERIFY(content->isAncestorOf(help));
    QVERIFY(!built.tools.settingsSection()->isAncestorOf(help));
    QVERIFY(help->textInteractionFlags().testFlag(Qt::TextSelectableByMouse));
    QVERIFY(help->text().contains(QStringLiteral("Show the whole page")));
    QVERIFY(help->text().contains(QStringLiteral("compressed")));
    QVERIFY(built.panel.findChild<QLabel *>(QStringLiteral("webtoonDrawHint")) == nullptr);

    auto *header = built.panel.findChild<QPushButton *>(QStringLiteral("webtoonHelpHeader"));
    QVERIFY(header != nullptr);
    auto *scroll = built.panel.findChild<QScrollArea *>(QStringLiteral("webtoonHelpScroll"));
    QVERIFY(scroll != nullptr);
    QVERIFY(!header->isChecked());
    QVERIFY(scroll->isHidden());
    header->click();
    QVERIFY(header->isChecked());
    QVERIFY(!scroll->isHidden());
    header->click();
    QVERIFY(scroll->isHidden());

    // It is below the history: the last group of the surface.
    auto *column = qobject_cast<QVBoxLayout *>(content->layout());
    QVERIFY(column != nullptr);
    auto *helpGroup = built.panel.findChild<QWidget *>(QStringLiteral("webtoonHelpGroup"));
    auto *historyGroup = built.panel.findChild<QWidget *>(QStringLiteral("webtoonHistoryGroup"));
    QVERIFY(helpGroup != nullptr);
    QVERIFY(historyGroup != nullptr);
    QVERIFY(column->indexOf(helpGroup) > column->indexOf(historyGroup));
}

void WebtoonSectionsTest::theGroupsStartExpanded()
{
    // Given the groups of a page, when the window is built, then every heading is
    // open but the help: nothing the page can do is behind a fold (X30).
    Tools built;
    for (const QString &group : { QStringLiteral("webtoonJoinGroup"), QStringLiteral("webtoonCutGroup"),
                                  QStringLiteral("webtoonViewGroup"), QStringLiteral("webtoonTurnGroup"),
                                  QStringLiteral("webtoonPageGroup") }) {
        auto *root = built.panel.findChild<QWidget *>(group);
        QVERIFY2(root != nullptr, qPrintable(group));
        const QString headerName = group.left(group.size() - 5) + QStringLiteral("Header");
        auto *header = built.panel.findChild<QPushButton *>(headerName);
        QVERIFY2(header != nullptr, qPrintable(headerName));
        QVERIFY2(header->isChecked(), qPrintable(headerName));
    }
    auto *helpHeader = built.panel.findChild<QPushButton *>(QStringLiteral("webtoonHelpHeader"));
    QVERIFY(helpHeader != nullptr);
    QVERIFY(!helpHeader->isChecked());
}

void WebtoonSectionsTest::aFoldedGroupGivesItsRoomBack()
{
    // Given a window as tall as its open groups,
    // When the reader folds one,
    // Then the window shrinks by that group's height, and opens again when the
    // group is unfolded.
    QWidget parent;
    parent.resize(1200, 900);
    parent.show();
    Tools built;
    built.panel.setParent(&parent);
    built.panel.restoreSize();
    built.panel.show();
    // The layout settles after the first turn: the window grows to the groups it
    // holds, so the "open" height is taken once it has stopped moving.
    QTest::qWait(100);
    const int openHeight = built.panel.height();

    auto *header = built.panel.findChild<QPushButton *>(QStringLiteral("webtoonTurnHeader"));
    QVERIFY(header != nullptr);
    header->click();
    QTRY_VERIFY(built.panel.height() < openHeight);
    QVERIFY(!header->isChecked());
    const int foldedHeight = built.panel.height();

    header->click();
    QTRY_VERIFY(header->isChecked());
    QTRY_VERIFY(built.panel.height() > foldedHeight);
    QCOMPARE(built.panel.height(), openHeight);
}

void WebtoonSectionsTest::theResetButtonPutsThePageUpright()
{
    // Given a page that has been turned or mirrored,
    // When the reader presses Reset,
    // Then the request is the one that clears both, next to the 180 degree turn.
    Tools built;
    auto *reset = button(built.panel, QStringLiteral("webtoonResetTransform"));
    QVERIFY(reset != nullptr);
    QCOMPARE(nameText(built.panel, QStringLiteral("webtoonResetTransform")), QStringLiteral("Reset"));
    QVERIFY(reset->toolTip().contains(QStringLiteral("upright")));

    QSignalSpy spy(&built.tools, &WebtoonTools::pageTransformRequested);
    reset->click();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.first().at(0).toInt(), int(WebtoonTools::ResetTransform));
}

void WebtoonSectionsTest::theHistoryGroupHoldsUndoAndTheSteps()
{
    // Given a history with a step to walk,
    // Then undo, redo and the list of steps are one group, and the group is not on
    // screen while there is nothing to walk.
    Tools built;
    auto *group = built.panel.findChild<QWidget *>(QStringLiteral("webtoonHistoryGroup"));
    auto *undo = button(built.panel, QStringLiteral("webtoonUndo"));
    auto *redo = button(built.panel, QStringLiteral("webtoonRedo"));
    auto *list = built.panel.findChild<QListWidget *>(QStringLiteral("webtoonHistoryList"));
    QVERIFY(group != nullptr);
    QVERIFY(undo != nullptr);
    QVERIFY(redo != nullptr);
    QVERIFY(list != nullptr);
    QVERIFY(group->isAncestorOf(undo));
    QVERIFY(group->isAncestorOf(redo));
    QVERIFY(group->isAncestorOf(list));
    QVERIFY(group->isHidden());

    built.tools.setHistory({ QStringLiteral("Opened"), QStringLiteral("Join below") }, 1);
    QVERIFY(!group->isHidden());
    QVERIFY(!undo->isHidden());
    QVERIFY(!redo->isHidden());
    QVERIFY(!list->isHidden());

    built.tools.setHistory({ QStringLiteral("Opened") }, 0);
    QVERIFY(group->isHidden());
}

void WebtoonSectionsTest::thePageRowJoinsAndSteps()
{
    Tools built;
    built.tools.setPageActions(true, true);
    auto *previous = button(built.panel, QStringLiteral("webtoonJoinPrevious"));
    auto *next = button(built.panel, QStringLiteral("webtoonJoinNext"));
    QVERIFY(previous != nullptr);
    QVERIFY(next != nullptr);
    QVERIFY(!previous->isHidden());
    QVERIFY(!next->isHidden());

    QSignalSpy joinSpy(&built.tools, &WebtoonTools::joinWithPreviousRequested);
    previous->click();
    QCOMPARE(joinSpy.count(), 1);
    QSignalSpy nextSpy(&built.tools, &WebtoonTools::joinWithNextRequested);
    next->click();
    QCOMPARE(nextSpy.count(), 1);

    auto *step = built.panel.findChild<QSpinBox *>(QStringLiteral("webtoonStep"));
    auto *forward = button(built.panel, QStringLiteral("webtoonStepForward"));
    QVERIFY(step != nullptr);
    QVERIFY(forward != nullptr);
    step->setValue(3);
    QSignalSpy stepSpy(&built.tools, &WebtoonTools::stepRequested);
    forward->click();
    QCOMPARE(stepSpy.count(), 1);
    QCOMPARE(stepSpy.first().at(0).toInt(), 3);

    // The orientation buttons ask for the transform by name, which is what the
    // viewer maps onto a Webtoon::PageTransform.
    auto *rotate = button(built.panel, QStringLiteral("webtoonRotateLeft"));
    QVERIFY(rotate != nullptr);
    QSignalSpy transformSpy(&built.tools, &WebtoonTools::pageTransformRequested);
    rotate->click();
    QCOMPARE(transformSpy.count(), 1);
    QCOMPARE(transformSpy.first().at(0).toInt(), int(WebtoonTools::RotateCounterClockwise));
}

void WebtoonSectionsTest::theViewRowChoosesTheSourceOrTheSlicedPage()
{
    Tools built;

    auto *source = button(built.panel, QStringLiteral("webtoonViewSource"));
    auto *sliced = button(built.panel, QStringLiteral("webtoonViewSliced"));
    QVERIFY(source != nullptr);
    QVERIFY(sliced != nullptr);
    QVERIFY(sliced->isChecked());
    QVERIFY(!source->isChecked());

    QSignalSpy viewSpy(&built.tools, &WebtoonTools::viewSourceChanged);
    source->click();
    QCOMPARE(viewSpy.count(), 1);
    QCOMPARE(viewSpy.first().at(0).toBool(), true);

    built.tools.setViewSource(false);
    QVERIFY(!source->isChecked());
    QVERIFY(sliced->isChecked());
}

void WebtoonSectionsTest::theResetButtonRestoresTheDefaultPlace()
{
    // The parent is declared first so it outlives the panel it owns.
    QWidget parent;
    parent.resize(1200, 900);
    parent.show();
    Tools built;
    built.panel.setParent(&parent);
    built.panel.show();
    built.panel.applyPositionFraction(QPointF(0.3, 0.4));
    built.panel.storePosition();
    QVERIFY(PanelLayoutStore::shared().hasPosition(QStringLiteral("webtoon")));

    auto *reset = button(built.panel, QStringLiteral("webtoonPanelReset"));
    QVERIFY(reset != nullptr);
    reset->click();

    QVERIFY(built.panel.isAtDefaultPosition());
    QCOMPARE(built.panel.positionFraction(), QPointF(-1, -1));
    QVERIFY(!PanelLayoutStore::shared().hasPosition(QStringLiteral("webtoon")));
    QCOMPARE(built.panel.x(), parent.width() - built.panel.width() - 8);
}

void WebtoonSectionsTest::theWaitExplanationNamesOnlyWhatWasDetected()
{
    using Webtoon::MeasurementOrigin;
    using Webtoon::WaitFacts;
    using Webtoon::WaitReason;

    // Nothing has been detected: no explanation is invented.
    WaitFacts facts;
    QVERIFY(Webtoon::waitReasons(facts).isEmpty());

    // A new book being measured: the first measurement is named, and an
    // unknown solid state is never called solid.
    facts.measuring = true;
    QVERIFY(Webtoon::waitReasons(facts) == QVector<WaitReason>({ WaitReason::FirstMeasurement }));

    // A non-solid archive adds no archive reason.
    facts.archiveSolid = ArchiveSolid::NotSolid;
    QVERIFY(Webtoon::waitReasons(facts) == QVector<WaitReason>({ WaitReason::FirstMeasurement }));

    // A solid archive reported by the backend says so beside the measurement.
    facts.archiveSolid = ArchiveSolid::Solid;
    QVERIFY(Webtoon::waitReasons(facts) ==
            QVector<WaitReason>({ WaitReason::FirstMeasurement, WaitReason::SolidArchive }));

    // A resumed measurement says it is resuming, never that this is the first.
    facts.origin = MeasurementOrigin::Resumed;
    QVERIFY(Webtoon::waitReasons(facts) ==
            QVector<WaitReason>({ WaitReason::ResumedMeasurement, WaitReason::SolidArchive }));

    // After Ready, a page still waiting for its bytes on a solid archive keeps
    // only the solid explanation.
    facts.measuring = false;
    facts.pageWaiting = true;
    QVERIFY(Webtoon::waitReasons(facts) == QVector<WaitReason>({ WaitReason::SolidArchive }));

    // The same page wait on an unknown archive claims nothing.
    facts.archiveSolid = ArchiveSolid::Unknown;
    QVERIFY(Webtoon::waitReasons(facts).isEmpty());

    // A finished book with nothing waiting hides even a solid archive's line.
    facts.pageWaiting = false;
    facts.archiveSolid = ArchiveSolid::Solid;
    QVERIFY(Webtoon::waitReasons(facts).isEmpty());
}

void WebtoonSectionsTest::theWaitExplanationFillsTheStatusBlockOnlyWhileItApplies()
{
    QWidget parent;
    parent.resize(1200, 900);
    parent.show();
    Tools built;
    built.panel.setParent(&parent);
    built.panel.show();

    auto *explanation = built.panel.findChild<QLabel *>(QStringLiteral("webtoonExplanation"));
    QVERIFY(explanation != nullptr);
    QVERIFY(explanation->isHidden());
    QVERIFY(explanation->text().isEmpty());

    // The status setter carries the explanation of a measurement, and the
    // separate setter refreshes it when only the reason changed.
    const QString first = QStringLiteral("First measurement: the book is decoded once.");
    built.tools.setStatus(QStringLiteral("Measuring the cuts..."), 3, 3, 0, 0, 0, 0, QString(), -1, first);
    QCOMPARE(explanation->text(), first);
    QVERIFY(!explanation->isHidden());

    const QString solid = QStringLiteral("This comic is stored as one solid archive.");
    built.tools.setWaitExplanation(solid);
    QCOMPARE(explanation->text(), solid);
    QVERIFY(!explanation->isHidden());

    // An empty explanation hides the line and gives its room back.
    built.tools.setWaitExplanation(QString());
    QVERIFY(explanation->isHidden());
    QVERIFY(explanation->text().isEmpty());
}

void WebtoonSectionsTest::cleanupTestCase()
{
    delete testSettings;
    testSettings = nullptr;
}

QTEST_MAIN(WebtoonSectionsTest)
#include "main.moc"
