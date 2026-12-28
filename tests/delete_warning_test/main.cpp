// The two confirmations of a deletion, driven like a reader drives them: a timer answers the
// modal box while the call that opened it waits in its own event loop.

#include "delete_warning.h"
#include "yacreader_global.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QKeyEvent>
#include <QMessageBox>
#include <QPointer>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <functional>

namespace {

// Answers each confirmation that opens while a `confirm...()` call is blocked in
// QMessageBox::exec(). A question the action did not answer is closed with No, so a broken
// key fails the test instead of leaving it waiting forever.
class ConfirmationDriver
{
public:
    ConfirmationDriver()
    {
        QObject::connect(&timer, &QTimer::timeout, [this] { answerActiveBox(); });
        timer.start(5);
    }

    // Returns whether the action answered the box; false lets the driver close it with No.
    void onDialog(std::function<bool(QMessageBox &)> action)
    {
        answer = std::move(action);
    }

    int seen() const { return questions; }
    int unanswered() const { return notAnswered; }

private:
    void answerActiveBox()
    {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (box == nullptr || box == last)
            return;

        last = box;
        ++questions;
        const bool answered = answer && answer(*box);
        if (!answered && box->isVisible()) {
            ++notAnswered;
            box->button(QMessageBox::No)->click();
        }
    }

    QTimer timer;
    std::function<bool(QMessageBox &)> answer;
    QPointer<QMessageBox> last;
    int questions { 0 };
    int notAnswered { 0 };
};

// The key goes to the widget that has the focus, as it does for a reader: a button that
// ignores it lets it travel up to the box, which is where the confirmation listens.
QWidget *focusedOr(QMessageBox &box)
{
    QWidget *focused = QApplication::focusWidget();
    return focused != nullptr ? focused : static_cast<QWidget *>(&box);
}

// Repeating the hold of the key that opened the dialog must not answer it.
bool sendAutoRepeatedDelete(QMessageBox &box)
{
    QKeyEvent repeat(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier, QString(), true);
    QApplication::sendEvent(focusedOr(box), &repeat);
    return box.isVisible();
}

} // namespace

class DeleteWarningTest : public QObject
{
    Q_OBJECT

private slots:
    void aNormalDeletionAsksEveryTime();
    void theDeleteKeyAnswersANormalDeletion();
    void aHeldDeleteKeyDoesNotAnswer();
    void theArrowKeysMoveTheFocusToCancel();
    void aPermanentDeletionAsksEveryTime();
    void theDeleteKeyAnswersAPermanentDeletion();
    void aRecycleTrashDeletionAsksWithNoInFocus();
    void aPermanentTrashDeletionNamesWhatCannotBeRecovered();
    void aSelectionInOneFolderAsksTheFileManagerOnce();
};

void DeleteWarningTest::aNormalDeletionAsksEveryTime()
{
    YACReader::DeletePreferences preferences;
    preferences.policy = YACReader::DeletePolicy::Trash;

    ConfirmationDriver driver;
    bool hasCheckBox = true;
    driver.onDialog([&hasCheckBox](QMessageBox &box) {
        hasCheckBox = box.checkBox() != nullptr;
        box.button(QMessageBox::No)->click();
        return !box.isVisible();
    });

    QVERIFY(!YACReader::confirmComicDeletion(nullptr, preferences));
    QVERIFY(!YACReader::confirmComicDeletion(nullptr, preferences));
    QCOMPARE(driver.seen(), 2);
    QCOMPARE(driver.unanswered(), 0);
    QVERIFY(!hasCheckBox);
}

void DeleteWarningTest::theDeleteKeyAnswersANormalDeletion()
{
    YACReader::DeletePreferences preferences;
    preferences.policy = YACReader::DeletePolicy::Trash;

    ConfirmationDriver driver;
    driver.onDialog([](QMessageBox &box) {
        QTest::keyClick(focusedOr(box), Qt::Key_Delete);
        return !box.isVisible();
    });

    QVERIFY(YACReader::confirmComicDeletion(nullptr, preferences));
    QCOMPARE(driver.seen(), 1);
    QCOMPARE(driver.unanswered(), 0);
}

void DeleteWarningTest::aHeldDeleteKeyDoesNotAnswer()
{
    YACReader::DeletePreferences preferences;

    ConfirmationDriver driver;
    bool stayedOpen = false;
    driver.onDialog([&stayedOpen](QMessageBox &box) {
        stayedOpen = sendAutoRepeatedDelete(box);
        QTest::keyClick(focusedOr(box), Qt::Key_Delete);
        return !box.isVisible();
    });

    QVERIFY(YACReader::confirmComicDeletion(nullptr, preferences));
    QCOMPARE(driver.seen(), 1);
    QCOMPARE(driver.unanswered(), 0);
    QVERIFY(stayedOpen);
}

void DeleteWarningTest::theArrowKeysMoveTheFocusToCancel()
{
    YACReader::DeletePreferences preferences;

    ConfirmationDriver driver;
    bool openedOnYes = false;
    bool rightMovedToNo = false;
    driver.onDialog([&](QMessageBox &box) {
        auto *yes = box.button(QMessageBox::Yes);
        auto *no = box.button(QMessageBox::No);
        openedOnYes = QApplication::focusWidget() == yes;
        QTest::keyClick(yes, Qt::Key_Right);
        rightMovedToNo = no->hasFocus();
        // The focused button is the dialog's default, so Enter answers the answer in focus.
        QTest::keyClick(focusedOr(box), Qt::Key_Return);
        return !box.isVisible();
    });

    QVERIFY(!YACReader::confirmComicDeletion(nullptr, preferences));
    QCOMPARE(driver.unanswered(), 0);
    QVERIFY(openedOnYes);
    QVERIFY(rightMovedToNo);
}

void DeleteWarningTest::aPermanentDeletionAsksEveryTime()
{
    ConfirmationDriver driver;
    bool hasCheckBox = true;
    bool openedOnNo = false;
    driver.onDialog([&](QMessageBox &box) {
        hasCheckBox = box.checkBox() != nullptr;
        openedOnNo = box.button(QMessageBox::No)->hasFocus();
        box.button(QMessageBox::No)->click();
        return !box.isVisible();
    });

    QVERIFY(!YACReader::confirmPermanentComicDeletion(nullptr));
    QVERIFY(!YACReader::confirmPermanentComicDeletion(nullptr));
    QCOMPARE(driver.seen(), 2);
    QCOMPARE(driver.unanswered(), 0);
    QVERIFY(!hasCheckBox);
    QVERIFY(openedOnNo);
}

void DeleteWarningTest::theDeleteKeyAnswersAPermanentDeletion()
{
    ConfirmationDriver driver;
    driver.onDialog([](QMessageBox &box) {
        QTest::keyClick(focusedOr(box), Qt::Key_Delete);
        return !box.isVisible();
    });

    QVERIFY(YACReader::confirmPermanentComicDeletion(nullptr));
    QCOMPARE(driver.seen(), 1);
    QCOMPARE(driver.unanswered(), 0);
}

void DeleteWarningTest::aRecycleTrashDeletionAsksWithNoInFocus()
{
    ConfirmationDriver driver;
    bool hasCheckBox = true;
    bool openedOnNo = false;
    QString title;
    QString text;
    driver.onDialog([&](QMessageBox &box) {
        hasCheckBox = box.checkBox() != nullptr;
        openedOnNo = box.button(QMessageBox::No)->hasFocus();
        title = box.windowTitle();
        text = box.text();
        box.button(QMessageBox::No)->click();
        return !box.isVisible();
    });

    QVERIFY(!YACReader::confirmRecycleTrashComic(nullptr));
    QVERIFY(!YACReader::confirmRecycleTrashComic(nullptr));
    QCOMPARE(driver.seen(), 2);
    QCOMPARE(driver.unanswered(), 0);
    QVERIFY(!hasCheckBox);
    QVERIFY(openedOnNo);
    QCOMPARE(title, QStringLiteral("Delete to the computer recycle bin"));
    QCOMPARE(text, QStringLiteral("The selected comics will be moved to the computer recycle bin and removed from the Trash."));
}

void DeleteWarningTest::aPermanentTrashDeletionNamesWhatCannotBeRecovered()
{
    ConfirmationDriver driver;
    bool hasCheckBox = true;
    bool openedOnNo = false;
    QString title;
    QString text;
    driver.onDialog([&](QMessageBox &box) {
        hasCheckBox = box.checkBox() != nullptr;
        openedOnNo = box.button(QMessageBox::No)->hasFocus();
        title = box.windowTitle();
        text = box.text();
        box.button(QMessageBox::No)->click();
        return !box.isVisible();
    });

    QVERIFY(!YACReader::confirmPermanentTrashComic(nullptr));
    QCOMPARE(driver.seen(), 1);
    QCOMPARE(driver.unanswered(), 0);
    QVERIFY(!hasCheckBox);
    QVERIFY(openedOnNo);
    QCOMPARE(title, QStringLiteral("Delete permanently (cannot be recovered)"));
    QCOMPARE(text, QStringLiteral("The selected comics will be permanently deleted from your disk. This cannot be recovered."));
}

void DeleteWarningTest::aSelectionInOneFolderAsksTheFileManagerOnce()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("a")));
    QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("b")));
    const QString aOne = QDir(dir.path()).filePath(QStringLiteral("a/one.cbz"));
    const QString aTwo = QDir(dir.path()).filePath(QStringLiteral("a/two.cbz"));
    const QString aMissing = QDir(dir.path()).filePath(QStringLiteral("a/gone.cbz"));
    const QString bOne = QDir(dir.path()).filePath(QStringLiteral("b/one.cbz"));
    for (const QString &path : { aOne, aTwo, bOne }) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("x");
    }

    // Two files of one folder are one reveal target; the duplicate is dropped.
    QCOMPARE(YACReader::fileManagerRevealTargets({ aOne, aOne, aTwo, bOne, QString() }),
             QStringList({ aOne, bOne }));
    // A missing first file does not steal the reveal from the file that is there.
    QCOMPARE(YACReader::fileManagerRevealTargets({ aMissing, aOne, bOne, aTwo }),
             QStringList({ aOne, bOne }));
    QVERIFY(YACReader::fileManagerRevealTargets({ QString(), QString() }).isEmpty());
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    DeleteWarningTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "main.moc"
