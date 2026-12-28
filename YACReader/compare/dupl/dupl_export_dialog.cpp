#include "dupl_export_dialog.h"

#include "dupl_export.h"
#include "dupl_merge_preview.h"
#include "dupl_session.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSet>
#include <QSizePolicy>
#include <QTabWidget>
#include <QTextOption>
#include <QVBoxLayout>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

QString slotSuffix(ExportSlot slot)
{
    switch (slot) {
    case ExportSlot::Left:
        return QStringLiteral("Left");
    case ExportSlot::Right:
        return QStringLiteral("Right");
    case ExportSlot::Merged:
        return QStringLiteral("Merged");
    }
    return QStringLiteral("Merged");
}

QString nativePath(const QString &path)
{
    return QDir::toNativeSeparators(path);
}

// A compact multi-line field for one logical file name: long names wrap across at least three
// visible lines and scroll vertically, and a line break can never enter the name.
class FileNameEdit : public QPlainTextEdit
{
public:
    explicit FileNameEdit(QWidget *parent = nullptr)
        : QPlainTextEdit(parent)
    {
        setTabChangesFocus(true);
        setLineWrapMode(QPlainTextEdit::WidgetWidth);
        setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setAcceptDrops(false);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        updateFixedHeight();
    }

protected:
    void changeEvent(QEvent *event) override
    {
        if (event->type() == QEvent::FontChange) {
            updateFixedHeight();
        }
        QPlainTextEdit::changeEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            event->ignore();
            return;
        }
        QPlainTextEdit::keyPressEvent(event);
    }

    void insertFromMimeData(const QMimeData *source) override
    {
        if (source == nullptr || !source->hasText()) {
            QPlainTextEdit::insertFromMimeData(source);
            return;
        }
        QString text = source->text();
        text.replace(QStringLiteral("\r\n"), QStringLiteral(" "));
        text.replace(QLatin1Char('\r'), QLatin1Char(' '));
        text.replace(QLatin1Char('\n'), QLatin1Char(' '));
        QMimeData cleaned;
        cleaned.setText(text);
        QPlainTextEdit::insertFromMimeData(&cleaned);
    }

private:
    void updateFixedHeight()
    {
        const QFontMetrics metrics(font());
        const int height = metrics.lineSpacing() * 3 + frameWidth() * 2 + int(document()->documentMargin() * 2.0) + 2;
        setFixedHeight(height);
    }
};

struct TargetPathLines {
    QString directory;
    QString name;
    QString extension;
};

// Split the resolved target path the way the settings page shows it: folder with its trailing
// separator, the file name stem and the extension with its dot.
TargetPathLines splitTargetPath(const QString &path)
{
    const QFileInfo info(path);
    const QString fileName = info.fileName();
    const int dot = fileName.lastIndexOf(QLatin1Char('.'));
    TargetPathLines lines;
    if (dot >= 0) {
        lines.name = fileName.left(dot);
        lines.extension = fileName.mid(dot);
    } else {
        lines.name = fileName;
    }
    lines.directory = QDir::toNativeSeparators(info.path());
    if (!lines.directory.endsWith(QLatin1Char('/')) && !lines.directory.endsWith(QLatin1Char('\\')))
        lines.directory += QDir::separator();
    return lines;
}

}

ExportDialog::ExportDialog(const ExportDialogPlan &plan, const ExportPreferences &preferences, QWidget *parent,
                           MergePreviewModel *previewModelArg)
    : QDialog(parent), plan(plan), current(preferences), previewModel(previewModelArg)
{
    setObjectName(QStringLiteral("duplExportDialog"));
    setWindowTitle(tr("Export marked pages"));
    setModal(true);
    setSizeGripEnabled(true);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(10);

    // How many archives the export writes. The same switch decides whether the settings below
    // show two tabs or one.
    auto *layoutGroup = new QGroupBox(tr("Export as"), this);
    layoutGroup->setObjectName(QStringLiteral("duplExportLayoutGroup"));
    auto *layoutGroupLayout = new QVBoxLayout(layoutGroup);
    layoutGroupLayout->setContentsMargins(8, 8, 8, 6);
    layoutGroupLayout->setSpacing(4);
    layoutMerged = new QRadioButton(tr("Merge both comics into one archive"), layoutGroup);
    layoutMerged->setObjectName(QStringLiteral("duplExportLayoutMerged"));
    layoutSeparate = new QRadioButton(tr("Export the two comics as two archives"), layoutGroup);
    layoutSeparate->setObjectName(QStringLiteral("duplExportLayoutSeparate"));
    layoutGroupLayout->addWidget(layoutMerged);
    layoutGroupLayout->addWidget(layoutSeparate);
    layout->addWidget(layoutGroup);

    // What the export keeps.
    auto *contentGroup = new QGroupBox(tr("Pages to export"), this);
    contentGroup->setObjectName(QStringLiteral("duplExportContentGroup"));
    auto *contentGroupLayout = new QVBoxLayout(contentGroup);
    contentGroupLayout->setContentsMargins(8, 8, 8, 6);
    contentGroupLayout->setSpacing(4);
    contentSavedOnly = new QRadioButton(tr("Only the pages marked to keep"), contentGroup);
    contentSavedOnly->setObjectName(QStringLiteral("duplExportContentSavedOnly"));
    contentNotDeleted = new QRadioButton(tr("All the pages not marked for deletion"), contentGroup);
    contentNotDeleted->setObjectName(QStringLiteral("duplExportContentNotDeleted"));
    contentGroupLayout->addWidget(contentSavedOnly);
    contentGroupLayout->addWidget(contentNotDeleted);
    layout->addWidget(contentGroup);

    if (previewModel != nullptr) {
        auto *previewGroup = new QGroupBox(tr("Merge order and marks"), this);
        previewGroup->setObjectName(QStringLiteral("duplExportPreviewGroup"));
        auto *previewLayout = new QVBoxLayout(previewGroup);
        previewLayout->setContentsMargins(6, 6, 6, 6);
        previewWidget = new MergePreviewView(previewGroup);
        previewWidget->setMinimumHeight(230);
        previewWidget->setModel(previewModel);
        previewLayout->addWidget(previewWidget);
        layout->addWidget(previewGroup, 1);

        current.content = previewModel->exportContent();
        contentSavedOnly->setChecked(current.content == ExportContent::SavedOnly);
        contentNotDeleted->setChecked(current.content == ExportContent::NotDeleted);
        // The panel and the dialog use one model: a mark, a move or a content change in either
        // place updates the other view and the counts immediately.
        connect(previewModel, &MergePreviewModel::exportContentChanged, this, [this](ExportContent content) {
            current.content = content;
            syncing = true;
            contentSavedOnly->setChecked(content == ExportContent::SavedOnly);
            contentNotDeleted->setChecked(content == ExportContent::NotDeleted);
            syncing = false;
            updatePreview();
            updateState();
        });
        connect(previewModel, &QAbstractItemModel::modelReset, this, [this] { updatePreview(); updateState(); });
        connect(previewModel, &QAbstractItemModel::dataChanged, this, [this] { updatePreview(); updateState(); });
        connect(previewModel, &MergePreviewModel::previewLayoutChanged, this, [this] { updatePreview(); updateState(); });
    }

    summary = new QLabel(this);
    summary->setObjectName(QStringLiteral("duplExportSummary"));
    summary->setWordWrap(true);
    QFont summaryFont = summary->font();
    summaryFont.setBold(true);
    summary->setFont(summaryFont);
    layout->addWidget(summary);

    tabs = new QTabWidget(this);
    tabs->setObjectName(QStringLiteral("duplExportTabs"));
    for (ExportSlot slot : { ExportSlot::Left, ExportSlot::Right, ExportSlot::Merged })
        buildPage(slot);
    layout->addWidget(tabs);

    details = new QLabel(this);
    details->setObjectName(QStringLiteral("duplExportDetails"));
    details->setWordWrap(true);
    details->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(details);

    auto *sides = new QGridLayout;
    sides->setContentsMargins(0, 0, 0, 0);
    sides->setHorizontalSpacing(8);
    sides->setVerticalSpacing(6);
    deleteLeftBox = new QCheckBox(tr("Delete the left file after the export"), this);
    deleteLeftBox->setObjectName(QStringLiteral("duplExportDeleteLeft"));
    deleteLeftBox->setChecked(false);
    deleteRightBox = new QCheckBox(tr("Delete the right file after the export"), this);
    deleteRightBox->setObjectName(QStringLiteral("duplExportDeleteRight"));
    deleteRightBox->setChecked(false);
    sides->addWidget(deleteLeftBox, 0, 0);
    sides->addWidget(deleteRightBox, 0, 1);
    layout->addLayout(sides);

    retain = new QLabel(tr("Both originals are kept by default. A checked file is deleted only after every archive "
                           "of the export has been written and read back, through the library's deletion policy "
                           "(trash or permanent)."),
                        this);
    retain->setObjectName(QStringLiteral("duplExportRetainHint"));
    retain->setWordWrap(true);
    retain->setFocusPolicy(Qt::NoFocus);
    retain->setProperty("role", QStringLiteral("hint"));
    layout->addWidget(retain);

    warning = new QLabel(this);
    warning->setObjectName(QStringLiteral("duplExportWarning"));
    warning->setWordWrap(true);
    warning->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(warning);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    buttons->setObjectName(QStringLiteral("duplExportButtons"));
    exportButton = buttons->addButton(tr("Export"), QDialogButtonBox::AcceptRole);
    exportButton->setObjectName(QStringLiteral("duplExportAccept"));
    exportButton->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    layoutMerged->setChecked(current.layout == ExportLayout::Merged);
    layoutSeparate->setChecked(current.layout == ExportLayout::Separate);
    contentSavedOnly->setChecked(current.content == ExportContent::SavedOnly);
    contentNotDeleted->setChecked(current.content == ExportContent::NotDeleted);

    connect(layoutMerged, &QRadioButton::toggled, this, [this](bool checked) {
        if (!checked || syncing)
            return;
        current.layout = ExportLayout::Merged;
        rebuildTabs();
        if (previewWidget != nullptr)
            previewWidget->setOrderEditingEnabled(true);
        updatePreview();
        updateState();
    });
    connect(layoutSeparate, &QRadioButton::toggled, this, [this](bool checked) {
        if (!checked || syncing)
            return;
        current.layout = ExportLayout::Separate;
        rebuildTabs();
        if (previewWidget != nullptr)
            previewWidget->setOrderEditingEnabled(false);
        updatePreview();
        updateState();
    });
    connect(contentSavedOnly, &QRadioButton::toggled, this, [this](bool checked) {
        if (!checked || syncing)
            return;
        current.content = ExportContent::SavedOnly;
        if (previewModel != nullptr)
            previewModel->setExportContent(current.content);
        updatePreview();
        updateState();
    });
    connect(contentNotDeleted, &QRadioButton::toggled, this, [this](bool checked) {
        if (!checked || syncing)
            return;
        current.content = ExportContent::NotDeleted;
        if (previewModel != nullptr)
            previewModel->setExportContent(current.content);
        updatePreview();
        updateState();
    });

    rebuildTabs();
    if (previewWidget != nullptr)
        previewWidget->setOrderEditingEnabled(current.layout == ExportLayout::Merged);
    updatePreview();
    updateState();
}

void ExportDialog::buildPage(ExportSlot slot)
{
    const int index = int(slot);
    const QString suffix = slotSuffix(slot);

    auto *page = new QWidget(tabs);
    page->setObjectName(QStringLiteral("duplExport%1Page").arg(suffix));
    // A page is a child of the dialog's tab widget from the start, but QTabWidget only manages
    // the pages it has been given with addTab(). Until then it must stay hidden: a visible
    // page would paint over the tab bar and the active page and take their mouse clicks.
    page->hide();
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);

    auto *folderLabel = new QLabel(tr("Folder"), page);
    folderLabel->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(folderLabel);

    auto *folderRow = new QHBoxLayout;
    folderRow->setContentsMargins(0, 0, 0, 0);
    folderRow->setSpacing(4);
    auto *folderEdit = new QLineEdit(page);
    folderEdit->setObjectName(QStringLiteral("duplExport%1Folder").arg(suffix));
    folderEdit->setText(current.destination(slot).directory);
    folderEdit->setPlaceholderText(tr("Automatic: %1").arg(nativePath(defaultDirectory(slot))));
    folderEdit->setToolTip(tr("Leave empty to write next to the comic, or choose another folder"));
    auto *browse = new QPushButton(tr("Choose\u2026"), page);
    browse->setObjectName(QStringLiteral("duplExport%1Browse").arg(suffix));
    browse->setFocusPolicy(Qt::NoFocus);
    connect(browse, &QPushButton::clicked, this, [this, folderEdit, slot] {
        const QString start = folderEdit->text().trimmed().isEmpty()
                ? defaultDirectory(slot)
                : folderEdit->text().trimmed();
        const QString chosen = QFileDialog::getExistingDirectory(this, tr("Choose export folder"), start);
        if (!chosen.isEmpty())
            folderEdit->setText(QDir::toNativeSeparators(chosen));
    });
    folderRow->addWidget(folderEdit, 1);
    folderRow->addWidget(browse, 0);
    layout->addLayout(folderRow);

    auto *nameLabel = new QLabel(tr("File name"), page);
    nameLabel->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(nameLabel);

    auto *nameEdit = new FileNameEdit(page);
    nameEdit->setObjectName(QStringLiteral("duplExport%1FileName").arg(suffix));
    nameEdit->setPlainText(current.destination(slot).fileName);
    nameEdit->setPlaceholderText(tr("Automatic: %1").arg(defaultFileName(slot)));
    nameEdit->setToolTip(tr("Leave empty for the automatic name; .cbz is added when missing"));
    layout->addWidget(nameEdit);

    auto *targetBox = new QWidget(page);
    targetBox->setObjectName(QStringLiteral("duplExport%1Target").arg(suffix));
    auto *targetLayout = new QVBoxLayout(targetBox);
    targetLayout->setContentsMargins(0, 0, 0, 0);
    targetLayout->setSpacing(0);
    const auto addTargetLine = [&](const QString &part) {
        auto *line = new QLabel(targetBox);
        line->setObjectName(QStringLiteral("duplExport%1Target%2").arg(suffix, part));
        line->setWordWrap(true);
        line->setTextFormat(Qt::PlainText);
        line->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        line->setFocusPolicy(Qt::ClickFocus);
        line->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        targetLayout->addWidget(line);
        return line;
    };
    QLabel *markerLabel = addTargetLine(QStringLiteral("Marker"));
    QLabel *directoryLabel = addTargetLine(QStringLiteral("Directory"));
    QLabel *nameLabelTarget = addTargetLine(QStringLiteral("Name"));
    QLabel *extensionLabel = addTargetLine(QStringLiteral("Extension"));
    auto *message = new QLabel(targetBox);
    message->setObjectName(QStringLiteral("duplExport%1TargetMessage").arg(suffix));
    message->setWordWrap(true);
    message->setTextFormat(Qt::PlainText);
    message->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    message->setFocusPolicy(Qt::ClickFocus);
    message->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    message->hide();
    targetLayout->addWidget(message);
    layout->addWidget(targetBox);

    layout->addStretch(1);

    folderEdits[index] = folderEdit;
    fileNameEdits[index] = nameEdit;
    targetBoxes[index] = targetBox;
    targetMarkers[index] = markerLabel;
    targetDirectories[index] = directoryLabel;
    targetNames[index] = nameLabelTarget;
    targetExtensions[index] = extensionLabel;
    targetMessages[index] = message;
    pages[index] = page;

    connect(folderEdit, &QLineEdit::textChanged, this, [this] { syncEditors(); });
    connect(nameEdit, &QPlainTextEdit::textChanged, this, [this] { syncEditors(); });
}

void ExportDialog::rebuildTabs()
{
    tabs->clear();
    // clear() removes the pages but does not delete them, and the pages that are not added
    // again are not hidden by it. Hide all of them before the active layout shows its own.
    for (QWidget *page : pages) {
        if (page != nullptr)
            page->hide();
    }
    if (current.layout == ExportLayout::Merged) {
        tabs->addTab(pages[int(ExportSlot::Merged)], tr("Merged"));
    } else {
        tabs->addTab(pages[int(ExportSlot::Left)], tr("Left pane"));
        tabs->addTab(pages[int(ExportSlot::Right)], tr("Right pane"));
    }
}

void ExportDialog::syncEditors()
{
    if (syncing)
        return;

    syncing = true;
    for (ExportSlot slot : { ExportSlot::Left, ExportSlot::Right, ExportSlot::Merged }) {
        const int index = int(slot);
        current.destination(slot).directory = folderEdits[index]->text().trimmed();
        current.destination(slot).fileName = fileNameEdits[index]->toPlainText().trimmed();
    }
    syncing = false;

    updatePreview();
    updateState();
}

QString ExportDialog::defaultDirectory(ExportSlot slot) const
{
    return defaultExportDirectory(slot, plan.leftPath, plan.rightPath);
}

QString ExportDialog::defaultFileName(ExportSlot slot) const
{
    return defaultExportFileName(slot, plan.leftPath, plan.rightPath);
}

QString ExportDialog::targetDirectory(ExportSlot slot) const
{
    return resolvedExportDirectory(current.destination(slot), slot, plan.leftPath, plan.rightPath);
}

QString ExportDialog::targetFileName(ExportSlot slot) const
{
    return resolvedExportFileName(current.destination(slot), slot, plan.leftPath, plan.rightPath);
}

bool ExportDialog::slotIsActive(ExportSlot slot) const
{
    if (current.layout == ExportLayout::Merged)
        return slot == ExportSlot::Merged;
    return slot == ExportSlot::Left || slot == ExportSlot::Right;
}

bool ExportDialog::sideIsExported(bool leftSide) const
{
    if (previewModel != nullptr) {
        const Book book = leftSide ? previewModel->leftBook() : previewModel->rightBook();
        return previewModel->selectedCount(book, current.content) > 0;
    }
    const bool savedOnly = current.content == ExportContent::SavedOnly;
    const int count = leftSide ? (savedOnly ? plan.leftSaved : plan.leftKept)
                               : (savedOnly ? plan.rightSaved : plan.rightKept);
    return count > 0;
}

int ExportDialog::pageCount(ExportSlot slot) const
{
    if (previewModel != nullptr) {
        const Book leftBook = previewModel->leftBook();
        const Book rightBook = previewModel->rightBook();
        switch (slot) {
        case ExportSlot::Left:
            return previewModel->pageCount(leftBook);
        case ExportSlot::Right:
            return previewModel->pageCount(rightBook);
        case ExportSlot::Merged:
            return previewModel->pageCount(leftBook) + previewModel->pageCount(rightBook);
        }
    }
    switch (slot) {
    case ExportSlot::Left:
        return plan.leftPages;
    case ExportSlot::Right:
        return plan.rightPages;
    case ExportSlot::Merged:
        return plan.leftPages + plan.rightPages;
    }
    return 0;
}

int ExportDialog::selectedCount(ExportSlot slot) const
{
    const bool savedOnly = current.content == ExportContent::SavedOnly;
    if (previewModel != nullptr) {
        const Book leftBook = previewModel->leftBook();
        const Book rightBook = previewModel->rightBook();
        switch (slot) {
        case ExportSlot::Left:
            return previewModel->selectedCount(leftBook, current.content);
        case ExportSlot::Right:
            return previewModel->selectedCount(rightBook, current.content);
        case ExportSlot::Merged:
            return previewModel->selectedCount(leftBook, current.content) + previewModel->selectedCount(rightBook, current.content);
        }
    }
    switch (slot) {
    case ExportSlot::Left:
        return savedOnly ? plan.leftSaved : plan.leftKept;
    case ExportSlot::Right:
        return savedOnly ? plan.rightSaved : plan.rightKept;
    case ExportSlot::Merged:
        return savedOnly ? plan.leftSaved + plan.rightSaved : plan.leftKept + plan.rightKept;
    }
    return 0;
}

void ExportDialog::updatePreview()
{
    // The export reserves each written archive's name before choosing the next
    // slot's target, so two separate archives aimed at the same folder and name
    // become "name.cbz" and "name (2).cbz". The preview walks the same active
    // slots in the same order with the same reservation set.
    QSet<QString> reserved;
    for (ExportSlot slot : { ExportSlot::Left, ExportSlot::Right, ExportSlot::Merged }) {
        const int index = int(slot);
        QWidget *targetBox = targetBoxes[index];
        if (targetBox == nullptr)
            continue;
        QLabel *marker = targetMarkers[index];
        QLabel *directory = targetDirectories[index];
        QLabel *name = targetNames[index];
        QLabel *extension = targetExtensions[index];
        QLabel *message = targetMessages[index];

        if (!slotIsActive(slot)) {
            marker->clear();
            directory->clear();
            name->clear();
            extension->clear();
            message->clear();
            targetBox->hide();
            continue;
        }
        targetBox->show();

        const int selected = selectedCount(slot);
        if (selected <= 0) {
            marker->hide();
            directory->hide();
            name->hide();
            extension->hide();
            message->setText(tr("No pages selected: this archive will be skipped."));
            message->show();
            continue;
        }

        marker->setText(tr("New file:"));
        marker->show();
        directory->show();
        name->show();
        extension->show();
        message->clear();
        message->hide();

        const QString directoryPath = targetDirectory(slot);
        const QString fileName = targetFileName(slot);
        QString target;
        if (exportFileNameIsValid(current.destination(slot).fileName) && QFileInfo(directoryPath).isDir()) {
            target = freeExportFilePath(directoryPath, fileName, reserved);
            reserved.insert(target.toLower());
        } else {
            target = QDir(directoryPath).filePath(fileName);
        }
        const TargetPathLines lines = splitTargetPath(target);
        directory->setText(lines.directory);
        name->setText(lines.name);
        extension->setText(lines.extension);
    }

    if (current.layout == ExportLayout::Merged) {
        summary->setText(tr("Merged: %1 of %2 pages selected.")
                                 .arg(selectedCount(ExportSlot::Merged))
                                 .arg(pageCount(ExportSlot::Merged)));
        details->setText(tr("The merged archive follows the order shown in the preview: by default the two books are "
                            "interleaved by page number with the left page first, and every drag or menu move replaces "
                            "that default order. Pages marked for deletion are always left out."));
    } else {
        summary->setText(tr("Left: %1 of %2 pages selected \u00b7 Right: %3 of %4 pages selected.")
                                 .arg(selectedCount(ExportSlot::Left))
                                 .arg(pageCount(ExportSlot::Left))
                                 .arg(selectedCount(ExportSlot::Right))
                                 .arg(pageCount(ExportSlot::Right)));
        details->setText(tr("Each archive keeps the page order and the original page names of its own comic when every "
                            "page has a unique source name; a comic whose pages have no usable names (for example a PDF) "
                            "numbers them from 01. A side with no selected pages is skipped."));
    }

    if (plan.anyPdf) {
        details->setText(details->text() + QLatin1Char('\n') + tr("A PDF page is exported as the image the reader rendered: the new file is a comic, not a PDF."));
    }
}

void ExportDialog::updateState()
{
    bool anyArchive = false;
    bool valid = true;
    QString message;

    for (ExportSlot slot : { ExportSlot::Left, ExportSlot::Right, ExportSlot::Merged }) {
        if (!slotIsActive(slot) || selectedCount(slot) <= 0)
            continue;
        anyArchive = true;

        if (!exportFileNameIsValid(current.destination(slot).fileName)) {
            valid = false;
            message = tr("The file name is not valid: do not use \\ / : * ? \" < > |, or end with a space or dot.");
            continue;
        }
        const QString directory = targetDirectory(slot);
        if (directory.isEmpty() || !QFileInfo(directory).isDir()) {
            valid = false;
            message = tr("The export folder does not exist: %1").arg(nativePath(directory));
            continue;
        }
        if (!QFileInfo(directory).isWritable()) {
            valid = false;
            message = tr("The export folder cannot be written: %1").arg(nativePath(directory));
        }
    }

    if (!anyArchive) {
        valid = false;
        message = tr("There are no pages selected for the export.");
    }

    // A side whose archive is skipped contributes no page to any archive: it must
    // not offer to delete its original after an export that never used it.
    const bool leftExported = sideIsExported(true);
    const bool rightExported = sideIsExported(false);
    if (deleteLeftBox != nullptr) {
        deleteLeftBox->setEnabled(leftExported);
        if (!leftExported)
            deleteLeftBox->setChecked(false);
    }
    if (deleteRightBox != nullptr) {
        deleteRightBox->setEnabled(rightExported);
        if (!rightExported)
            deleteRightBox->setChecked(false);
    }

    warning->setText(message);
    warning->setVisible(!message.isEmpty());
    if (exportButton != nullptr)
        exportButton->setEnabled(valid);
}

bool ExportDialog::deleteLeft() const
{
    return deleteLeftBox != nullptr && deleteLeftBox->isEnabled() && deleteLeftBox->isChecked();
}

bool ExportDialog::deleteRight() const
{
    return deleteRightBox != nullptr && deleteRightBox->isEnabled() && deleteRightBox->isChecked();
}

}
}
}
