#include "webtoon_goto_dialog.h"

#include "configuration.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QShowEvent>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {

// A page field is a spin box and the line edit it focuses; a key can arrive on
// either.
bool belongsTo(const QSpinBox *field, const QObject *watched)
{
    if (field == nullptr) {
        return false;
    }
    if (watched == field) {
        return true;
    }
    const auto *widget = qobject_cast<const QWidget *>(watched);
    return widget != nullptr && field->isAncestorOf(widget);
}

} // namespace

WebtoonGoToDialog::WebtoonGoToDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Go to page"));
    setModal(true);

    pageSpinBox = new QSpinBox(this);
    pageSpinBox->setObjectName(QStringLiteral("webtoonGoToPage"));
    pageSpinBox->setRange(1, 1);
    pageSpinBox->setToolTip(tr("Type a page and press Enter, or jump by the step below with + and -."));

    pageCountLabel = new QLabel(QStringLiteral("/ 1"), this);

    auto *pageRow = new QHBoxLayout;
    pageRow->addWidget(pageSpinBox, 1);
    pageRow->addWidget(pageCountLabel);

    virtualSpinBox = new QSpinBox(this);
    virtualSpinBox->setObjectName(QStringLiteral("webtoonGoToVirtual"));
    virtualSpinBox->setRange(1, 1);
    virtualSpinBox->setToolTip(tr("Type a sliced page and press Enter, or jump by the step below with + and -."));

    virtualCountLabel = new QLabel(QStringLiteral("/ 1"), this);

    auto *virtualRow = new QHBoxLayout;
    virtualRow->addWidget(virtualSpinBox, 1);
    virtualRow->addWidget(virtualCountLabel);

    auto *form = new QFormLayout;
    form->addRow(tr("Page of the file:"), pageRow);
    form->addRow(tr("Virtual page:"), virtualRow);

    virtualHint = new QLabel(tr("The virtual page numbers exist once every page of the comic has been measured."), this);
    virtualHint->setWordWrap(true);

    goToPageButton = new QPushButton(tr("Go to page"), this);
    goToVirtualButton = new QPushButton(tr("Go to virtual page"), this);

    auto *buttons = new QDialogButtonBox(this);
    buttons->addButton(goToPageButton, QDialogButtonBox::AcceptRole);
    buttons->addButton(goToVirtualButton, QDialogButtonBox::AcceptRole);
    buttons->addButton(QDialogButtonBox::Cancel);

    connect(goToPageButton, &QPushButton::clicked, this, [this] {
        rememberUnit(0);
        accept();
        emit goToPage(pageSpinBox->value() - 1);
    });
    connect(goToVirtualButton, &QPushButton::clicked, this, [this] {
        rememberUnit(1);
        accept();
        emit goToVirtualPage(virtualSpinBox->value() - 1);
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // Typing a number turns a page field into a destination; the page the window
    // opened with is not a typed number, so + and - still jump from it.
    for (QSpinBox *field : { pageSpinBox, virtualSpinBox }) {
        field->installEventFilter(this);
        if (QLineEdit *edit = field->findChild<QLineEdit *>()) {
            edit->installEventFilter(this);
            const bool virtualField = field == virtualSpinBox;
            connect(edit, &QLineEdit::textEdited, this, [this, virtualField] {
                if (virtualField) {
                    virtualTyped = true;
                } else {
                    pageTyped = true;
                }
            });
        }
    }

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(virtualHint);

    // Relative jump in the unit of the middle view: the page of the file or the
    // sliced page, as the reader is reading them.
    auto *jumpRow = new QHBoxLayout;
    jumpRow->addWidget(new QLabel(tr("Relative jump:"), this));
    jumpSpinBox = new QSpinBox(this);
    jumpSpinBox->setObjectName(QStringLiteral("webtoonJumpStep"));
    jumpSpinBox->setRange(1, 999);
    jumpSpinBox->setValue(Configuration::getConfiguration().getWebtoonJumpStep());
    jumpSpinBox->installEventFilter(this);
    if (auto *edit = jumpSpinBox->findChild<QLineEdit *>()) {
        edit->installEventFilter(this);
    }
    jumpRow->addWidget(jumpSpinBox, 1);
    jumpSmallerButton = new QPushButton(tr("Lower page number"), this);
    jumpSmallerButton->setObjectName(QStringLiteral("webtoonJumpSmaller"));
    jumpLargerButton = new QPushButton(tr("Higher page number"), this);
    jumpLargerButton->setObjectName(QStringLiteral("webtoonJumpLarger"));
    jumpRow->addWidget(jumpSmallerButton);
    jumpRow->addWidget(jumpLargerButton);
    layout->addLayout(jumpRow);
    layout->addWidget(buttons);
    connect(jumpSmallerButton, &QPushButton::clicked, this, [this] {
        emit jumpBy(-jumpSpinBox->value());
        accept();
    });
    connect(jumpLargerButton, &QPushButton::clicked, this, [this] {
        emit jumpBy(jumpSpinBox->value());
        accept();
    });
    // A step typed in this window is the default from now on, as the panel's own
    // step row is.
    connect(jumpSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, [](int step) {
        Configuration::getConfiguration().setWebtoonJumpStep(step);
    });

    setVirtualPageCount(0);
}

void WebtoonGoToDialog::rememberUnit(int unit)
{
    Configuration::getConfiguration().setWebtoonGotoUnit(unit);
}

void WebtoonGoToDialog::setPageCount(int pages)
{
    pages = qMax(1, pages);
    pageSpinBox->setRange(1, pages);
    pageCountLabel->setText(QStringLiteral("/ %1").arg(pages));
}

void WebtoonGoToDialog::setVirtualPageCount(int pages)
{
    const bool available = pages > 0;
    virtualSpinBox->setEnabled(available);
    virtualCountLabel->setEnabled(available);
    goToVirtualButton->setEnabled(available);
    virtualHint->setVisible(!available);

    if (available) {
        virtualSpinBox->setRange(1, pages);
        virtualCountLabel->setText(QStringLiteral("/ %1").arg(pages));
    } else {
        virtualSpinBox->setRange(1, 1);
        virtualCountLabel->setText(QStringLiteral("/ -"));
    }
}

void WebtoonGoToDialog::setCurrentPage(int page)
{
    pageSpinBox->setValue(qBound(1, page, pageSpinBox->maximum()));
}

void WebtoonGoToDialog::setCurrentVirtualPage(int page)
{
    if (page > 0) {
        virtualSpinBox->setValue(qBound(1, page, virtualSpinBox->maximum()));
    }
}

void WebtoonGoToDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    // The step is read again on every opening; changing it here writes it back
    // through the connection in the constructor.
    {
        const QSignalBlocker blocker(jumpSpinBox);
        jumpSpinBox->setValue(Configuration::getConfiguration().getWebtoonJumpStep());
    }
    // The field the reader last navigated in gets the keyboard. A window nobody
    // has used opens on the sliced page when its numbers exist, because that is
    // the unit the mode reads; without them the file page is the only one.
    pageTyped = false;
    virtualTyped = false;
    const int stored = Configuration::getConfiguration().getWebtoonGotoUnit();
    const int unit = stored < 0 ? (virtualSpinBox->isEnabled() ? 1 : 0) : stored;
    QSpinBox *field = (unit == 1 && virtualSpinBox->isEnabled()) ? virtualSpinBox : pageSpinBox;
    field->setFocus(Qt::OtherFocusReason);
    if (QLineEdit *edit = field->findChild<QLineEdit *>()) {
        edit->selectAll();
    }
}

bool WebtoonGoToDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() != QEvent::KeyPress) {
        return QDialog::eventFilter(watched, event);
    }
    auto *key = static_cast<QKeyEvent *>(event);
    const int step = jumpSpinBox->value();

    if (belongsTo(jumpSpinBox, watched)) {
        switch (key->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            emit jumpBy(step);
            accept();
            return true;
        case Qt::Key_Plus:
        case Qt::Key_Equal:
            emit jumpBy(step);
            accept();
            return true;
        case Qt::Key_Minus:
            emit jumpBy(-step);
            accept();
            return true;
        default:
            break;
        }
        return QDialog::eventFilter(watched, event);
    }

    // A page field: with no number typed it is a keyboard for relative jumps in
    // its own unit; a typed number makes it the destination, and + / - are then
    // the box's own step.
    QSpinBox *field = nullptr;
    int unit = 0;
    bool typed = false;
    if (belongsTo(pageSpinBox, watched)) {
        field = pageSpinBox;
        unit = 0;
        typed = pageTyped;
    } else if (belongsTo(virtualSpinBox, watched)) {
        field = virtualSpinBox;
        unit = 1;
        typed = virtualTyped;
    } else {
        return QDialog::eventFilter(watched, event);
    }

    // The number a field opens with is the page the reader is on, not something
    // they typed: the first digit starts the number they mean instead of being
    // inserted into it.
    if (!typed) {
        const QString text = key->text();
        if (text.size() == 1 && text.at(0).isDigit()) {
            if (QLineEdit *edit = field->findChild<QLineEdit *>()) {
                edit->clear();
            }
        }
    }

    switch (key->key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        rememberUnit(unit);
        accept();
        if (typed) {
            if (unit == 0) {
                emit goToPage(field->value() - 1);
            } else {
                emit goToVirtualPage(field->value() - 1);
            }
        } else if (unit == 0) {
            emit jumpPagesBy(step);
        } else {
            emit jumpVirtualPagesBy(step);
        }
        return true;
    case Qt::Key_Plus:
    case Qt::Key_Equal:
    case Qt::Key_Minus: {
        const int direction = key->key() == Qt::Key_Minus ? -1 : 1;
        if (typed) {
            field->stepBy(direction);
            return true;
        }
        rememberUnit(unit);
        accept();
        if (unit == 0) {
            emit jumpPagesBy(direction * step);
        } else {
            emit jumpVirtualPagesBy(direction * step);
        }
        return true;
    }
    default:
        break;
    }
    return QDialog::eventFilter(watched, event);
}
