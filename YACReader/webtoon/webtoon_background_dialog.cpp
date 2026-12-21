#include "webtoon_background_dialog.h"

#include <QCheckBox>
#include <QColor>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QtGlobal>

namespace {

QString colorText(const Webtoon::BackgroundColor &color)
{
    return QStringLiteral("#%1%2%3")
            .arg(color.red, 2, 16, QLatin1Char('0'))
            .arg(color.green, 2, 16, QLatin1Char('0'))
            .arg(color.blue, 2, 16, QLatin1Char('0'))
            .toUpper();
}

// A white square on a white window needs an edge of its own.
QString swatchStyle(const Webtoon::BackgroundColor &color)
{
    const bool light = color.red > 235 && color.green > 235 && color.blue > 235;
    return QStringLiteral("background: rgb(%1, %2, %3); border: 1px solid %4;")
            .arg(color.red)
            .arg(color.green)
            .arg(color.blue)
            .arg(light ? QStringLiteral("#8a8a8a") : QStringLiteral("#3a3a3a"));
}

} // namespace

WebtoonBackgroundDialog::WebtoonBackgroundDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Empty band colours of this comic"));
    setModal(false);
    setWindowFlag(Qt::Window);
    resize(460, 360);

    auto *layout = new QVBoxLayout(this);
    summary = new QLabel(this);
    summary->setWordWrap(true);
    layout->addWidget(summary);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto *content = new QWidget(scroll);
    rows = new QVBoxLayout(content);
    rows->setContentsMargins(4, 4, 4, 4);
    rows->setSpacing(8);
    rows->addStretch(1);
    scroll->setWidget(content);
    layout->addWidget(scroll, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto *apply = new QPushButton(tr("Use these colours"), this);
    buttons->addButton(apply, QDialogButtonBox::AcceptRole);
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Close"));
    connect(apply, &QPushButton::clicked, this, &WebtoonBackgroundDialog::applyChoices);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::hide);
    layout->addWidget(buttons);
}

void WebtoonBackgroundDialog::setCandidates(const QVector<Webtoon::BackgroundCandidate> &candidates,
                                            const QVector<Webtoon::BackgroundColor> &kept)
{
    // The rows are rebuilt every time the window opens: the book keeps being
    // measured, so a list captured at the first measurement goes stale.
    checkBoxes.clear();
    colors.clear();
    while (QLayoutItem *item = rows->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->deleteLater();
        }
        delete item;
    }

    if (candidates.isEmpty()) {
        summary->setText(tr("Nothing measured yet. The colours of the comic appear here once its pages have been read."));
        rows->addStretch(1);
        return;
    }

    summary->setText(tr("Every band with no artwork is compressed by default. Untick a colour to keep the "
                        "bands of that colour on the page: a page still ends there, but the rows are not "
                        "dropped. The numbers are file pages."));

    for (const Webtoon::BackgroundCandidate &candidate : candidates) {
        auto *row = new QWidget(this);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);

        auto *check = new QCheckBox(row);
        bool ticked = true;
        for (const Webtoon::BackgroundColor &color : kept) {
            if (color.matches(candidate.color.red, candidate.color.green, candidate.color.blue)) {
                ticked = false;
                break;
            }
        }
        check->setChecked(ticked);
        rowLayout->addWidget(check);
        checkBoxes.append(check);
        colors.append(candidate.color);

        auto *swatch = new QLabel(row);
        swatch->setFixedSize(28, 20);
        swatch->setStyleSheet(swatchStyle(candidate.color));
        swatch->setToolTip(colorText(candidate.color));
        rowLayout->addWidget(swatch);

        auto *label = new QLabel(tr("%1 pages, %2 bands").arg(candidate.pages).arg(candidate.bands), row);
        rowLayout->addWidget(label, 1);

        for (const int page : candidate.examples) {
            auto *jump = new QPushButton(QString::number(page), row);
            jump->setFlat(true);
            jump->setToolTip(tr("Show file page %1").arg(page));
            jump->setMaximumWidth(64);
            connect(jump, &QPushButton::clicked, this, [this, page] { emit pageRequested(page); });
            rowLayout->addWidget(jump);
        }

        rows->addWidget(row);
    }
    rows->addStretch(1);
}

void WebtoonBackgroundDialog::applyChoices()
{
    QVector<Webtoon::BackgroundColor> kept;
    for (int index = 0; index < checkBoxes.size(); ++index) {
        if (checkBoxes.at(index)->isChecked()) {
            continue;
        }
        kept.append(colors.at(index));
    }
    emit applied(kept);
}
