#include "cut_colors_widget.h"

#include "appearance_configuration.h"

#include <QColorDialog>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QToolButton>

namespace {

// A stored value is written in the one form the field shows; anything the field
// typed without a `#` is read the way the reader meant it.
QColor colorFromField(const QString &text)
{
    const QString value = text.trimmed();
    return QColor::fromString(value.startsWith(QLatin1Char('#')) ? value : QLatin1Char('#') + value);
}

} // namespace

CutColorsWidget::CutColorsWidget(AppearanceConfiguration *config, QWidget *parent)
    : QWidget(parent), config(config)
{
    auto *layout = new QGridLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setHorizontalSpacing(8);
    layout->setVerticalSpacing(6);

    buildRow(layout, 0, inOut, tr("Pages to keep (in/out)"), QStringLiteral("cutColorsInOut"), AppearanceConfiguration::defaultCutInOutColor(), [config] { return config->cutInOutColor(); }, [config](const QColor &color) { config->setCutInOutColor(color); });
    buildRow(layout, 1, removal, tr("Pages marked for removal"), QStringLiteral("cutColorsRemoval"), AppearanceConfiguration::defaultCutRemovalColor(), [config] { return config->cutRemovalColor(); }, [config](const QColor &color) { config->setCutRemovalColor(color); });

    if (config != nullptr) {
        connect(config, &AppearanceConfiguration::cutColorsChanged, this, &CutColorsWidget::refreshAll);
    }
    refreshAll();
}

void CutColorsWidget::buildRow(QGridLayout *layout, int index, Row &row, const QString &label,
                               const QString &objectName, const QColor &defaultColor,
                               std::function<QColor()> read, std::function<void(const QColor &)> write)
{
    row.read = std::move(read);
    row.write = std::move(write);
    row.defaultColor = defaultColor;

    auto *name = new QLabel(label, this);
    layout->addWidget(name, index, 0);

    row.swatch = new QToolButton(this);
    row.swatch->setObjectName(objectName + QStringLiteral("Swatch"));
    row.swatch->setFixedSize(36, 20);
    row.swatch->setToolTip(tr("Choose this colour"));
    layout->addWidget(row.swatch, index, 1);
    connect(row.swatch, &QToolButton::clicked, this, [this, &row] { pickColor(row); });

    row.hex = new QLineEdit(this);
    row.hex->setObjectName(objectName + QStringLiteral("Hex"));
    row.hex->setMaxLength(9);
    row.hex->setToolTip(tr("The colour as #RRGGBB; #RGB is accepted too"));
    layout->addWidget(row.hex, index, 2);
    connect(row.hex, &QLineEdit::editingFinished, this, [this, &row] { commitHex(row); });

    row.reset = new QToolButton(this);
    row.reset->setObjectName(objectName + QStringLiteral("Reset"));
    row.reset->setText(tr("Reset"));
    row.reset->setToolTip(tr("Go back to the built-in colour"));
    layout->addWidget(row.reset, index, 3);
    connect(row.reset, &QToolButton::clicked, this, [this, &row] {
        if (row.write) {
            row.write(row.defaultColor);
        }
    });
}

void CutColorsWidget::refreshRow(Row &row)
{
    if (!row.read || row.swatch == nullptr || row.hex == nullptr) {
        return;
    }
    const QColor color = row.read();
    row.swatch->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 1px solid palette(mid); border-radius: 3px; }")
                                      .arg(color.name(QColor::HexRgb)));
    row.hex->setStyleSheet(QString());
    row.hex->setText(color.name(QColor::HexRgb));
}

void CutColorsWidget::refreshAll()
{
    refreshRow(inOut);
    refreshRow(removal);
}

void CutColorsWidget::commitHex(Row &row)
{
    if (!row.write || row.hex == nullptr) {
        return;
    }
    const QColor color = colorFromField(row.hex->text());
    if (!color.isValid()) {
        // The field keeps what was typed so it can be corrected, and says that
        // nothing was stored.
        row.hex->setStyleSheet(QStringLiteral("QLineEdit { border: 1px solid #C62828; }"));
        return;
    }
    row.write(color);
    // The configuration may normalize the value; show what it now holds.
    refreshRow(row);
}

void CutColorsWidget::pickColor(Row &row)
{
    if (!row.read || !row.write) {
        return;
    }
    // A non-modal picker: the settings window may be open beside the page, and a
    // modal dialog would hide the marks it is changing. One at a time is enough.
    if (auto *open = findChild<QColorDialog *>()) {
        open->raise();
        open->activateWindow();
        return;
    }
    auto *dialog = new QColorDialog(row.read(), this);
    dialog->setObjectName(QStringLiteral("cutColorsPicker"));
    dialog->setAttribute(Qt::WA_DeleteOnClose, true);
    dialog->setOption(QColorDialog::ShowAlphaChannel, false);
    Row *target = &row;
    connect(dialog, &QColorDialog::colorSelected, this, [target](const QColor &color) {
        if (color.isValid() && target->write) {
            target->write(color);
        }
    });
    dialog->show();
}
