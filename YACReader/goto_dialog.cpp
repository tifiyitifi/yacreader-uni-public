#include "goto_dialog.h"

#include "configuration.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QShowEvent>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

// A spin box receives its keys on the box and on the line edit inside it.
bool belongsTo(const QWidget *field, const QObject *watched)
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

QLineEdit *lineEditOf(QWidget *field)
{
    if (auto *edit = qobject_cast<QLineEdit *>(field)) {
        return edit;
    }
    return field != nullptr ? field->findChild<QLineEdit *>() : nullptr;
}

} // namespace

GoToDialog::GoToDialog(QWidget *parent)
    : QDialog(parent)
{
    setupUI();
    initTheme(this);
}

void GoToDialog::setupUI()
{
    Configuration &configuration = Configuration::getConfiguration();

    textLabel = new QLabel(tr("Page: "));
    pageNumber = new QLineEdit;
    pageNumber->setObjectName(QStringLiteral("goToPageNumber"));
    v = new QIntValidator(this);
    v->setBottom(1);
    pageNumber->setValidator(v);
    pageNumber->setToolTip(tr("Type a page and press Enter. Tab moves to the relative jump."));
    textLabel->setBuddy(pageNumber);
    textLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    goToButton = new QPushButton(tr("Go To"));
    goToButton->setObjectName(QStringLiteral("goToGoButton"));
    // No default button: Enter belongs to the field it is typed in (a page, or
    // a relative step), and a default button would jump a second time.
    goToButton->setAutoDefault(false);
    connect(goToButton, &QAbstractButton::clicked, this, &GoToDialog::goTo);
    closeButton = new QPushButton(tr("Close"));
    closeButton->setObjectName(QStringLiteral("goToCloseButton"));
    closeButton->setAutoDefault(false);
    connect(closeButton, &QAbstractButton::clicked, this, &QWidget::close);

    auto topLayout = new QHBoxLayout;

    topLayout->addWidget(textLabel);
    topLayout->addWidget(pageNumber);

    auto bottomLayout = new QHBoxLayout;
    bottomLayout->addStretch();
    bottomLayout->addWidget(goToButton);
    bottomLayout->addWidget(closeButton);

    // A jump relative to the page on screen: a reader who is "ten pages
    // further" does not know the number they want.
    auto *jumpRow = new QHBoxLayout;
    jumpRow->addWidget(new QLabel(tr("Relative jump : ")));
    jumpSpinBox = new QSpinBox;
    jumpSpinBox->setObjectName(QStringLiteral("goToJumpStep"));
    jumpSpinBox->setRange(1, 999);
    jumpSpinBox->setValue(configuration.getReaderJumpStep());
    jumpSpinBox->setToolTip(tr("Enter or + jumps to the higher page number, - to the lower one"));
    if (auto *edit = jumpSpinBox->findChild<QLineEdit *>()) {
        edit->installEventFilter(this);
    }
    jumpRow->addWidget(jumpSpinBox, 1);
    jumpBack = new QPushButton(tr("Lower page number"));
    jumpBack->setObjectName(QStringLiteral("goToJumpBack"));
    jumpBack->setAutoDefault(false);
    jumpForward = new QPushButton(tr("Higher page number"));
    jumpForward->setObjectName(QStringLiteral("goToJumpForward"));
    jumpForward->setAutoDefault(false);
    jumpRow->addWidget(jumpBack);
    jumpRow->addWidget(jumpForward);
    connect(jumpBack, &QPushButton::clicked, this, [this] { jumpRelative(-jumpSpinBox->value(), RelativeField); });
    connect(jumpForward, &QPushButton::clicked, this, [this] { jumpRelative(jumpSpinBox->value(), RelativeField); });

    keepOpenCheckBox = new QCheckBox(tr("Keep this window open after a jump"));
    keepOpenCheckBox->setObjectName(QStringLiteral("goToKeepOpen"));
    keepOpenCheckBox->setChecked(configuration.getReaderGotoKeepOpen());
    connect(keepOpenCheckBox, &QCheckBox::toggled, this, [](bool keepOpen) {
        Configuration::getConfiguration().setReaderGotoKeepOpen(keepOpen);
    });
    rememberFocusCheckBox = new QCheckBox(tr("Remember the focused jump (page or relative)"));
    rememberFocusCheckBox->setObjectName(QStringLiteral("goToRememberFocus"));
    rememberFocusCheckBox->setChecked(configuration.getReaderGotoRememberField());
    connect(rememberFocusCheckBox, &QCheckBox::toggled, this, [](bool remember) {
        Configuration::getConfiguration().setReaderGotoRememberField(remember);
    });

    // The help is a fold: once it has been read it can go away, and the window
    // keeps its controls and its two checkboxes. The fold is remembered.
    helpToggle = new QToolButton;
    helpToggle->setObjectName(QStringLiteral("goToHelpToggle"));
    helpToggle->setText(tr("Help"));
    helpToggle->setCheckable(true);
    helpToggle->setAutoRaise(true);
    helpToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    helpLabel = new QLabel(tr("Type a page number and press Enter to go to it, or leave the field empty and press "
                              "Enter to jump by the step. Tab moves between the page field and the relative jump; "
                              "there, + or Enter jumps to the higher page number and - to the lower one. A jump "
                              "can leave this window open for the next one, and the window can open on the field "
                              "you used last."));
    helpLabel->setObjectName(QStringLiteral("goToHelpText"));
    helpLabel->setWordWrap(true);
    const bool helpShown = !configuration.getReaderGotoHelpCollapsed();
    helpToggle->setChecked(helpShown);
    helpToggle->setArrowType(helpShown ? Qt::DownArrow : Qt::RightArrow);
    helpLabel->setVisible(helpShown);
    connect(helpToggle, &QToolButton::toggled, this, [this](bool shown) {
        helpLabel->setVisible(shown);
        helpToggle->setArrowType(shown ? Qt::DownArrow : Qt::RightArrow);
        Configuration::getConfiguration().setReaderGotoHelpCollapsed(!shown);
    });

    auto mainLayout = new QVBoxLayout;
    mainLayout->addWidget(numPagesLabel = new QLabel(tr("Total pages: ")));
    mainLayout->addLayout(topLayout);
    mainLayout->addLayout(jumpRow);
    mainLayout->addWidget(keepOpenCheckBox);
    mainLayout->addWidget(rememberFocusCheckBox);
    mainLayout->addWidget(helpToggle);
    mainLayout->addWidget(helpLabel);
    mainLayout->addStretch();
    mainLayout->addLayout(bottomLayout);

    auto imgMainLayout = new QHBoxLayout;
    imgLabel = new QLabel();
    imgMainLayout->addWidget(imgLabel);
    imgMainLayout->addLayout(mainLayout);

    setLayout(imgMainLayout);

    setWindowTitle(tr("Go to..."));
    setModal(true);

    // The keyboard of the window, in the order Tab walks it: the two fields,
    // the two directions, the choices, then the buttons.
    setTabOrder(pageNumber, jumpSpinBox);
    setTabOrder(jumpSpinBox, jumpBack);
    setTabOrder(jumpBack, jumpForward);
    setTabOrder(jumpForward, keepOpenCheckBox);
    setTabOrder(keepOpenCheckBox, rememberFocusCheckBox);
    setTabOrder(rememberFocusCheckBox, helpToggle);
    setTabOrder(helpToggle, goToButton);
    setTabOrder(goToButton, closeButton);

    // The field tracks the keyboard; a button click leaves it on the field the
    // jump was asked from.
    pageNumber->installEventFilter(this);
    connect(pageNumber, &QLineEdit::returnPressed, this, &GoToDialog::goTo);
}

void GoToDialog::goTo()
{
    const QString typed = pageNumber->text();
    if (typed.isEmpty()) {
        // The page field with no number is a relative jump: Enter moves by the
        // default step to the higher page, the same as + in the step field.
        jumpRelative(jumpSpinBox->value(), PageField);
        return;
    }

    const unsigned int page = typed.toInt();
    if (page >= 1 && page <= v->top()) {
        saveFocus();
        emit goToPage(page - 1);
        if (!keepOpenCheckBox->isChecked()) {
            close();
        } else {
            pageNumber->setFocus(Qt::OtherFocusReason);
            pageNumber->selectAll();
        }
    }
}

void GoToDialog::jumpRelative(int step, Field field)
{
    focusedField = field;
    saveFocus();
    emit jumpBy(step);
    if (!keepOpenCheckBox->isChecked()) {
        close();
        return;
    }
    QWidget *target = field == RelativeField ? static_cast<QWidget *>(jumpSpinBox)
                                             : static_cast<QWidget *>(pageNumber);
    if (QLineEdit *edit = lineEditOf(target)) {
        edit->setFocus(Qt::OtherFocusReason);
        edit->selectAll();
    } else {
        target->setFocus(Qt::OtherFocusReason);
    }
}

void GoToDialog::saveFocus()
{
    if (rememberFocusCheckBox->isChecked()) {
        Configuration::getConfiguration().setReaderGotoLastField(focusedField);
    }
}

int GoToDialog::openingField() const
{
    Configuration &configuration = Configuration::getConfiguration();
    if (configuration.getReaderGotoRememberField()) {
        const int last = configuration.getReaderGotoLastField();
        if (last == PageField || last == RelativeField) {
            return last;
        }
    }
    return configuration.getReaderGotoDefaultField() == RelativeField ? RelativeField : PageField;
}

void GoToDialog::setNumPages(unsigned int numPages)
{
    numPagesLabel->setText(tr("Total pages: ") + QString::number(numPages));
    v->setTop(numPages);
}

void GoToDialog::open()
{
    pageNumber->clear();
    QDialog::open();
}

void GoToDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    // Every opening starts from the reader's default step, so Enter without
    // digits always means "the default number of pages".
    {
        const QSignalBlocker blocker(jumpSpinBox);
        jumpSpinBox->setValue(Configuration::getConfiguration().getReaderJumpStep());
    }

    focusedField = openingField();
    QWidget *field = focusedField == RelativeField ? static_cast<QWidget *>(jumpSpinBox)
                                                   : static_cast<QWidget *>(pageNumber);
    // The line edit is the widget that really takes the keyboard, inside a
    // spin box as well as for the plain page field.
    if (QLineEdit *edit = lineEditOf(field)) {
        edit->setFocus(Qt::OtherFocusReason);
        edit->selectAll();
    } else {
        field->setFocus(Qt::OtherFocusReason);
    }
}

void GoToDialog::closeEvent(QCloseEvent *event)
{
    saveFocus();
    QDialog::closeEvent(event);
}

bool GoToDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::FocusIn) {
        if (watched == pageNumber) {
            focusedField = PageField;
        } else if (belongsTo(jumpSpinBox, watched)) {
            focusedField = RelativeField;
        }
    }

    // An empty page field does not emit returnPressed (a validator with a
    // minimum makes it intermediate), so the default relative jump is taken
    // from here.
    if (watched == pageNumber && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && pageNumber->text().isEmpty()) {
            jumpRelative(jumpSpinBox->value(), PageField);
            return true;
        }
    }

    if (belongsTo(jumpSpinBox, watched) && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        const int step = jumpSpinBox->value();
        switch (key->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Plus:
        case Qt::Key_Equal:
            jumpRelative(step, RelativeField);
            return true;
        case Qt::Key_Minus:
            jumpRelative(-step, RelativeField);
            return true;
        default:
            break;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void GoToDialog::applyTheme(const Theme &theme)
{
    imgLabel->setPixmap(theme.dialogIcons.goToDialogIcon);
}
