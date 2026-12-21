#include "appearance_configuration.h"
#include "cut_colors_widget.h"

#include <QLineEdit>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

// The two colour rows of the cut marks: a typed hex value and the reset button
// write the shared settings, and an invalid value is not stored.
class CutColorsWidgetTest : public QObject
{
    Q_OBJECT
private slots:
    void theFieldsShowTheStoredColours();
    void aTypedHexValueIsStored();
    void aValueWithoutTheHashIsAccepted();
    void aShortHexValueIsAccepted();
    void anInvalidValueIsNotStored();
    void resetGoesBackToTheBuiltInColour();
};

namespace {
QLineEdit *hexField(CutColorsWidget &widget, const QString &name)
{
    return widget.findChild<QLineEdit *>(name + QStringLiteral("Hex"));
}
QToolButton *button(CutColorsWidget &widget, const QString &name)
{
    return widget.findChild<QToolButton *>(name);
}
void typeAndCommit(QLineEdit *field, const QString &text)
{
    field->setText(text);
    QTest::keyClick(field, Qt::Key_Return);
}
} // namespace

void CutColorsWidgetTest::theFieldsShowTheStoredColours()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AppearanceConfiguration config(dir.filePath("appearance.ini"));
    CutColorsWidget widget(&config);

    QCOMPARE(hexField(widget, QStringLiteral("cutColorsInOut"))->text(),
             AppearanceConfiguration::defaultCutInOutColor().name());
    QCOMPARE(hexField(widget, QStringLiteral("cutColorsRemoval"))->text(),
             AppearanceConfiguration::defaultCutRemovalColor().name());
}

void CutColorsWidgetTest::aTypedHexValueIsStored()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AppearanceConfiguration config(dir.filePath("appearance.ini"));
    CutColorsWidget widget(&config);
    QSignalSpy spy(&config, &AppearanceConfiguration::cutColorsChanged);

    typeAndCommit(hexField(widget, QStringLiteral("cutColorsInOut")), QStringLiteral("#00ff00"));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(config.cutInOutColor().name(), QStringLiteral("#00ff00"));

    // The field shows the colour the configuration now holds, in its one form.
    QCOMPARE(hexField(widget, QStringLiteral("cutColorsInOut"))->text(), QStringLiteral("#00ff00"));
    QCOMPARE(config.cutRemovalColor().name(), AppearanceConfiguration::defaultCutRemovalColor().name());
}

void CutColorsWidgetTest::aValueWithoutTheHashIsAccepted()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AppearanceConfiguration config(dir.filePath("appearance.ini"));
    CutColorsWidget widget(&config);

    typeAndCommit(hexField(widget, QStringLiteral("cutColorsRemoval")), QStringLiteral("112233"));
    QCOMPARE(config.cutRemovalColor().name(), QStringLiteral("#112233"));
}

void CutColorsWidgetTest::aShortHexValueIsAccepted()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AppearanceConfiguration config(dir.filePath("appearance.ini"));
    CutColorsWidget widget(&config);

    typeAndCommit(hexField(widget, QStringLiteral("cutColorsInOut")), QStringLiteral("#0f0"));
    QCOMPARE(config.cutInOutColor().name(), QStringLiteral("#00ff00"));
}

void CutColorsWidgetTest::anInvalidValueIsNotStored()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AppearanceConfiguration config(dir.filePath("appearance.ini"));
    CutColorsWidget widget(&config);
    const QString before = config.cutInOutColor().name();
    QSignalSpy spy(&config, &AppearanceConfiguration::cutColorsChanged);

    QLineEdit *field = hexField(widget, QStringLiteral("cutColorsInOut"));
    typeAndCommit(field, QStringLiteral("not a colour"));
    QCOMPARE(spy.count(), 0);
    QCOMPARE(config.cutInOutColor().name(), before);
    // The field says that nothing was stored instead of pretending it was.
    QVERIFY(!field->styleSheet().isEmpty());

    // A valid value clears the mark.
    typeAndCommit(field, QStringLiteral("#123456"));
    QCOMPARE(config.cutInOutColor().name(), QStringLiteral("#123456"));
    QVERIFY(field->styleSheet().isEmpty());
}

void CutColorsWidgetTest::resetGoesBackToTheBuiltInColour()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AppearanceConfiguration config(dir.filePath("appearance.ini"));
    CutColorsWidget widget(&config);

    config.setCutRemovalColor(QColor(QStringLiteral("#00ff00")));
    QCOMPARE(hexField(widget, QStringLiteral("cutColorsRemoval"))->text(), QStringLiteral("#00ff00"));

    button(widget, QStringLiteral("cutColorsRemovalReset"))->click();
    QCOMPARE(config.cutRemovalColor().name(), AppearanceConfiguration::defaultCutRemovalColor().name());
    QCOMPARE(hexField(widget, QStringLiteral("cutColorsRemoval"))->text(),
             AppearanceConfiguration::defaultCutRemovalColor().name());
}

QTEST_MAIN(CutColorsWidgetTest)

#include "main.moc"
