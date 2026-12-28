#include "save_edited_copy_dialog.h"

#include "page_edit_naming.h"
#include "wheel_guard.h"
#include "yacreader_global.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace YACReader {
namespace PageEdit {

SaveEditedCopyDialog::SaveEditedCopyDialog(const SaveEditedCopyRequest &request, QWidget *parent)
    : QDialog(parent), request(request)
{
    currentRule = request.initialRule;
    buildUi();
    updateRule();
    updatePreview();

    // A short screen gets a scrolling panel instead of buttons below the desktop.
    // The floor keeps the scroll area from collapsing to a couple of lines when
    // the dialog is first laid out.
    const QScreen *screen = this->screen();
    const int available = screen != nullptr ? qMax(400, screen->availableGeometry().height() - 60) : 900;
    const int preferred = qMin(700, available);
    setMinimumHeight(preferred);
    setMaximumHeight(qMax(preferred, available));
}

void SaveEditedCopyDialog::buildUi()
{
    setObjectName(QStringLiteral("saveEditedCopyDialog"));
    setWindowTitle(tr("Save the cut copy"));
    setWindowModality(Qt::WindowModal);
    setMinimumWidth(560);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    // The panel grew with the comparison group: on a short screen the content
    // scrolls instead of pushing the buttons off the window.
    auto *scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("saveEditedCopyScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget(scroll);
    auto *root = new QVBoxLayout(content);
    root->setContentsMargins(16, 14, 16, 12);
    root->setSpacing(10);
    scroll->setWidget(content);
    outer->addWidget(scroll, 1);

    summaryLabel = new QLabel(this);
    summaryLabel->setObjectName(QStringLiteral("saveEditedCopySummary"));
    summaryLabel->setWordWrap(true);
    root->addWidget(summaryLabel);

    // What this file can become. The writer refuses anything but a zip
    // container, and this is where the reader learns it: before choosing a name,
    // not after the write failed.
    auto *fileBox = new QGroupBox(tr("This file"), this);
    auto *fileLayout = new QVBoxLayout(fileBox);
    fileLayout->setContentsMargins(10, 8, 10, 10);
    fileLayout->setSpacing(6);

    const SourceKind kind = sourceKindFor(request.sourcePath);
    writable = sourceKindIsWritable(kind);
    const QString sourceSuffix = QFileInfo(request.sourcePath).suffix().toUpper();

    QString fileText;
    QStringList details;
    switch (kind) {
    case SourceKind::Zip:
        fileText = tr("A %1 file. The copy is written as a zip and keeps the name and the order of every page.")
                           .arg(sourceSuffix);
        details << tr("The pages are copied byte for byte, without re-encoding, so the images are exactly the "
                      "ones in the original.")
                << tr("The copy keeps the extension of this file: a .cbz stays a .cbz and a .zip stays a .zip.")
                << tr("The original file is only read; it is never modified.");
        break;
    case SourceKind::OtherArchive:
        // The one thing the reader can do with a format it cannot write: copy
        // the pages out. Saying it here is the difference between "the reader
        // refuses my book" and "the reader saved my cut as a .cbz".
        fileText = tr("A %1 file. This container cannot be written back, so the copy is packed as a .cbz: the "
                      "pages are copied as they are and keep their names and order.")
                           .arg(sourceSuffix);
        details << tr("The pages are copied byte for byte, without re-encoding, so the images are exactly the "
                      "ones in the original.")
                << tr("RAR, 7z, tar and ARJ have no open writer, and the bundled 7-Zip can only read them. That "
                      "is why the copy leaves as a .cbz, a plain zip that every comic reader opens, instead of "
                      "pretending to be a .%1.")
                           .arg(sourceSuffix.toLower())
                << tr("The original file is only read; it is never modified.");
        break;
    case SourceKind::Folder:
        fileText = tr("A folder comic. This reader cannot write one yet.");
        break;
    case SourceKind::Pdf:
        fileText = tr("A PDF. This reader cannot write one yet.");
        break;
    case SourceKind::Epub:
        fileText = tr("An EPUB. This reader cannot write one yet.");
        break;
    case SourceKind::Other:
        fileText = tr("A %1 file. The reader cannot repack this kind of file; convert it to .cbz first.")
                           .arg(sourceSuffix);
        break;
    case SourceKind::Missing:
        fileText = tr("The file is no longer where the reader opened it.");
        break;
    }

    if (request.slicedPages) {
        // A sliced copy is not a subset of archive entries: every page is the
        // slice the reader sees, composed from the strips it was cut from.
        fileText = tr("A sliced webtoon. The copy is written as a .cbz of PNG pages: one page for every slice "
                      "you keep, cut and joined as you browse it.");
        details.clear();
        details << tr("Each page is composed from the source strips, then encoded as PNG. A page the slicer left "
                      "whole keeps its own picture; a page that joins two files is stacked in reading order.")
                << tr("This copy is a new comic. It cannot be compared page by page with the original, because its "
                      "pages are new images rather than the original entries.")
                << tr("The original file is only read; it is never modified.");
    }

    fileLabel = new QLabel(fileText, fileBox);
    fileLabel->setObjectName(QStringLiteral("saveEditedCopyFile"));
    fileLabel->setWordWrap(true);
    fileLayout->addWidget(fileLabel);

    // What the copy is made of, folded away: the reader who just wants to save
    // does not have to read it, and the one who wonders why a .rar becomes a
    // .cbz finds the answer in one click. The state survives between saves.
    if (!details.isEmpty()) {
        formatDetailsButton = new QToolButton(fileBox);
        formatDetailsButton->setObjectName(QStringLiteral("saveEditedCopyFormatDetails"));
        formatDetailsButton->setText(tr("How the copy is written"));
        formatDetailsButton->setCheckable(true);
        formatDetailsButton->setAutoRaise(true);
        formatDetailsButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        formatDetailsButton->setArrowType(Qt::RightArrow);
        formatDetailsButton->setFocusPolicy(Qt::NoFocus);
        fileLayout->addWidget(formatDetailsButton, 0, Qt::AlignLeft);

        formatDetailsLabel = new QLabel(details.join(QLatin1Char('\n')), fileBox);
        formatDetailsLabel->setObjectName(QStringLiteral("saveEditedCopyFormatDetailsText"));
        formatDetailsLabel->setWordWrap(true);
        formatDetailsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        formatDetailsLabel->setContentsMargins(18, 0, 0, 0);
        fileLayout->addWidget(formatDetailsLabel);

        connect(formatDetailsButton, &QToolButton::toggled, this, &SaveEditedCopyDialog::setFormatNotesExpanded);
    }

    // page-edit: what the copy takes from the book it was cut from. A copy made
    // from a book of a library can carry the descriptive record; one made
    // outside every library has no record to take.
    if (!request.copyInLibrary) {
        auto *inheritanceLabel = new QLabel(tr("The copy sits outside every library, so no metadata, tags or reading "
                                               "lists can come with it."),
                                            fileBox);
        inheritanceLabel->setObjectName(QStringLiteral("saveEditedCopyInheritance"));
        inheritanceLabel->setWordWrap(true);
        fileLayout->addWidget(inheritanceLabel);
    }

    if (!writable) {
        // Danger red, not the removal colour of the cut marks: this warns about
        // the copy, and it stays red whatever colours the reader picked for the
        // marks on the pages.
        fileLabel->setStyleSheet(QStringLiteral("QLabel { background: rgba(198, 40, 40, 0.18);"
                                                " border: 1px solid rgba(198, 40, 40, 0.65);"
                                                " border-radius: 4px; padding: 8px; }"));
    }
    root->addWidget(fileBox);

    if (request.copyInLibrary) {
        auto *inheritBox = new QGroupBox(tr("Copy record"), this);
        auto *inheritLayout = new QVBoxLayout(inheritBox);
        inheritLayout->setContentsMargins(10, 8, 10, 10);
        inheritLayout->setSpacing(6);

        inheritMetadataBox = new QCheckBox(tr("Let the copy inherit the metadata and tags of the original"), inheritBox);
        inheritMetadataBox->setObjectName(QStringLiteral("saveEditedCopyInheritMetadata"));
        inheritMetadataBox->setChecked(request.inheritMetadata);
        inheritLayout->addWidget(inheritMetadataBox);

        inheritListsBox = new QCheckBox(tr("Also add the copy to the reading lists of the original"), inheritBox);
        inheritListsBox->setObjectName(QStringLiteral("saveEditedCopyInheritLists"));
        inheritListsBox->setChecked(request.inheritLists && request.inheritMetadata);
        inheritListsBox->setEnabled(request.inheritMetadata);
        inheritLayout->addWidget(inheritListsBox);

        auto *inheritNote = new QLabel(tr("The description, tags, type and rating come with the copy. Reading progress, "
                                          "bookmarks and the read state stay with the original."),
                                       inheritBox);
        inheritNote->setObjectName(QStringLiteral("saveEditedCopyInheritNote"));
        inheritNote->setWordWrap(true);
        inheritNote->setTextInteractionFlags(Qt::TextSelectableByMouse);
        inheritLayout->addWidget(inheritNote);

        connect(inheritMetadataBox, &QCheckBox::toggled, this, [this](bool on) {
            if (inheritListsBox != nullptr)
                inheritListsBox->setEnabled(on);
        });

        root->addWidget(inheritBox);
    }

    // Folded unless the reader unfolded it the last time.
    setFormatNotesExpanded(request.formatNotesExpanded);

    // What leaves the book. The page numbers match the reader's, so they can be
    // found again on the page they were marked on.
    QLabel *removedLabel = new QLabel(this);
    removedLabel->setObjectName(QStringLiteral("saveEditedCopyRemoved"));
    removedLabel->setWordWrap(true);
    if (request.removed.isEmpty()) {
        removedLabel->hide();
    } else {
        QStringList numbers;
        QList<int> removedPages = request.removed.values();
        std::sort(removedPages.begin(), removedPages.end());
        for (const int page : std::as_const(removedPages))
            numbers << QString::number(page + 1);
        removedLabel->setText(tr("Marked for removal (%1): %2").arg(removedPages.size()).arg(numbers.join(QStringLiteral(", "))));
    }
    root->addWidget(removedLabel);

    if (!request.thumbnails.isEmpty()) {
        removedList = new QListWidget(this);
        removedList->setObjectName(QStringLiteral("saveEditedCopyThumbnails"));
        removedList->setViewMode(QListView::IconMode);
        removedList->setFlow(QListView::LeftToRight);
        removedList->setWrapping(false);
        removedList->setMovement(QListView::Static);
        removedList->setResizeMode(QListView::Adjust);
        removedList->setSelectionMode(QAbstractItemView::NoSelection);
        removedList->setFocusPolicy(Qt::NoFocus);
        removedList->setIconSize(QSize(64, 88));
        removedList->setSpacing(8);
        removedList->setFixedHeight(120);
        for (const auto &thumbnail : request.thumbnails) {
            auto *item = new QListWidgetItem(QIcon(thumbnail.second), QString::number(thumbnail.first + 1));
            // The page number is what the reader sees in the rail; the archive
            // entry name is what leaves the file, so both are named here.
            if (thumbnail.first >= 0 && thumbnail.first < request.pageNames.size()) {
                item->setToolTip(tr("Page %1 — %2").arg(thumbnail.first + 1).arg(request.pageNames.at(thumbnail.first)));
            }
            removedList->addItem(item);
        }
        root->addWidget(removedList);
    }

    auto *ruleBox = new QGroupBox(tr("What to keep"), this);
    auto *ruleLayout = new QVBoxLayout(ruleBox);
    ruleLayout->setContentsMargins(10, 8, 10, 10);
    ruleLayout->setSpacing(6);
    keepRangesButton = new QRadioButton(ruleLabel(CutRule::KeepRanges), ruleBox);
    keepRangesButton->setObjectName(QStringLiteral("saveEditedCopyKeepRanges"));
    combinedButton = new QRadioButton(ruleLabel(CutRule::KeepRangesMinusRemoved), ruleBox);
    combinedButton->setObjectName(QStringLiteral("saveEditedCopyCombined"));
    removeOnlyButton = new QRadioButton(ruleLabel(CutRule::RemoveOnly), ruleBox);
    removeOnlyButton->setObjectName(QStringLiteral("saveEditedCopyRemoveOnly"));
    ruleLayout->addWidget(keepRangesButton);
    ruleLayout->addWidget(combinedButton);
    ruleLayout->addWidget(removeOnlyButton);
    ruleNoteLabel = new QLabel(ruleBox);
    ruleNoteLabel->setObjectName(QStringLiteral("saveEditedCopyRuleNote"));
    ruleNoteLabel->setWordWrap(true);
    ruleLayout->addWidget(ruleNoteLabel);
    root->addWidget(ruleBox);

    auto *nameBox = new QGroupBox(tr("File name"), this);
    auto *nameLayout = new QVBoxLayout(nameBox);
    nameLayout->setContentsMargins(10, 8, 10, 10);
    nameLayout->setSpacing(6);
    patternEdit = new QLineEdit(request.pattern, nameBox);
    patternEdit->setObjectName(QStringLiteral("saveEditedCopyPattern"));
    patternEdit->setToolTip(tr("{name} is the name of this file, {index} the first free number. "
                               "The extension is the one the copy is written with."));
    nameLayout->addWidget(patternEdit);
    previewLabel = new QLabel(nameBox);
    previewLabel->setObjectName(QStringLiteral("saveEditedCopyPreview"));
    previewLabel->setWordWrap(true);
    previewLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    nameLayout->addWidget(previewLabel);
    root->addWidget(nameBox);

    auto *afterBox = new QGroupBox(tr("After saving"), this);
    auto *afterLayout = new QVBoxLayout(afterBox);
    afterLayout->setContentsMargins(10, 8, 10, 10);
    afterLayout->setSpacing(6);
    compareButton = new QRadioButton(tr("Keep both files and compare them side by side"), afterBox);
    compareButton->setObjectName(QStringLiteral("saveEditedCopyCompare"));
    keepBothButton = new QRadioButton(tr("Keep both files"), afterBox);
    keepBothButton->setObjectName(QStringLiteral("saveEditedCopyKeepBoth"));
    // A file outside every library has no library trash to move to: it always
    // goes to the system recycle bin, whatever the library delete policy says.
    const bool movesToRecycleBin = !request.copyInLibrary ||
            YACReader::deletePreferences().policy == YACReader::DeletePolicy::RecycleBin;
    deleteButton = new QRadioButton(movesToRecycleBin
                                            ? tr("Move the original to the computer recycle bin")
                                            : tr("Move the original to the library trash"),
                                    afterBox);
    deleteButton->setObjectName(QStringLiteral("saveEditedCopyDeleteOriginal"));
    // Keeping both files and showing what came out is the choice that touches
    // nothing and still lets the reader check the result; the comparison is one
    // button away in the result dialog. The previous choice comes back, except
    // the destructive one, which always falls back to keeping both.
    switch (request.afterSaveChoice) {
    case int(SavedCopyChoice::Compare):
        compareButton->setChecked(true);
        break;
    default:
        // The destructive answer is never restored: a stored 2 reads as "keep
        // both", so an old or hand-edited setting cannot delete the original
        // with the Enter key the dialog opens on.
        keepBothButton->setChecked(true);
        break;
    }
    if (request.slicedPages) {
        // The pair window matches archive entries and compares their bytes; a
        // sliced copy has neither. It is a comic of its own, so the option is
        // not offered at all.
        compareButton->setChecked(false);
        compareButton->setEnabled(false);
        compareButton->setVisible(false);
        keepBothButton->setChecked(true);
    }
    afterLayout->addWidget(compareButton);
    afterLayout->addWidget(keepBothButton);
    afterLayout->addWidget(deleteButton);

    // The mode can be left for the reader, or stay on with the marks intact so
    // another copy can be saved with another rule. The choice is the reader's and
    // it is remembered.
    exitAfterSaveBox = new QCheckBox(tr("Leave cut mode once the copy is written"), afterBox);
    exitAfterSaveBox->setObjectName(QStringLiteral("saveEditedCopyExitAfterSave"));
    exitAfterSaveBox->setChecked(request.exitAfterSave);
    afterLayout->addWidget(exitAfterSaveBox);
    root->addWidget(afterBox);

    // What the panel is also for: the comparison of this book with a copy already
    // saved from it. It stays reachable after the report is closed, which is why
    // it lives here instead of in that report.
    auto *compareBox = new QGroupBox(tr("Compare with a copy"), this);
    auto *compareLayout = new QVBoxLayout(compareBox);
    compareLayout->setContentsMargins(10, 8, 10, 10);
    compareLayout->setSpacing(6);

    copiesBox = new QComboBox(compareBox);
    copiesBox->setObjectName(QStringLiteral("saveEditedCopyCopies"));
    if (request.copies.isEmpty()) {
        copiesBox->addItem(tr("No copy has been saved from this book yet."));
        copiesBox->setEnabled(false);
    } else {
        for (const SavedCopy &copy : request.copies) {
            copiesBox->addItem(copyLabel(copy), copy.path);
        }
    }
    compareLayout->addWidget(copiesBox);

    auto *compareRow = new QHBoxLayout();
    compareRow->setContentsMargins(0, 0, 0, 0);
    compareRow->setSpacing(8);
    compareNowButton = new QPushButton(tr("Compare"), compareBox);
    compareNowButton->setObjectName(QStringLiteral("saveEditedCopyCompareNow"));
    compareNowButton->setEnabled(!request.copies.isEmpty());
    pickButton = new QPushButton(tr("Choose another file..."), compareBox);
    pickButton->setObjectName(QStringLiteral("saveEditedCopyPick"));
    compareRow->addWidget(compareNowButton);
    compareRow->addWidget(pickButton);
    compareRow->addStretch();
    compareLayout->addLayout(compareRow);

    // The window says the same thing again when the two files barely share a page;
    // here it is the warning that comes before the choice.
    auto *compareNote = new QLabel(tr("Only a copy of this book pairs page by page. Another comic shows a page "
                                      "against nothing, then nothing against a page, which says nothing about "
                                      "the copy."),
                                   compareBox);
    compareNote->setObjectName(QStringLiteral("saveEditedCopyCompareNote"));
    compareNote->setWordWrap(true);
    compareNote->setEnabled(false);
    compareLayout->addWidget(compareNote);
    // A file that cannot be written has no copies to compare with; the group is
    // not a way to compare two arbitrary PDFs.
    compareBox->setVisible(writable && !request.slicedPages);
    root->addWidget(compareBox);

    connect(compareNowButton, &QPushButton::clicked, this, [this] {
        if (copiesBox == nullptr || copiesBox->currentData().toString().isEmpty()) {
            return;
        }
        compareInstead = true;
        compareWith = copiesBox->currentData().toString();
        reject();
    });
    connect(pickButton, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(
                this, tr("Choose a file to compare"),
                QFileInfo(request.sourcePath).absolutePath(),
                tr("Comics (*.cbz *.zip *.cbr *.rar *.cb7 *.7z *.cbt *.tar *.arj);;All files (*)"));
        if (path.isEmpty()) {
            return;
        }
        compareInstead = true;
        compareWith = path;
        reject();
    });

    auto *buttons = new QDialogButtonBox(this);
    saveButton = buttons->addButton(tr("Save copy"), QDialogButtonBox::AcceptRole);
    saveButton->setObjectName(QStringLiteral("saveEditedCopyAccept"));
    saveButton->setDefault(true);
    auto *cancel = buttons->addButton(QDialogButtonBox::Cancel);
    cancel->setText(tr("Cancel"));

    auto *buttonHolder = new QWidget(this);
    auto *buttonLayout = new QVBoxLayout(buttonHolder);
    buttonLayout->setContentsMargins(16, 6, 16, 12);
    buttonLayout->addWidget(buttons);
    outer->addWidget(buttonHolder);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(patternEdit, &QLineEdit::textChanged, this, &SaveEditedCopyDialog::updatePreview);
    connect(keepRangesButton, &QRadioButton::toggled, this, &SaveEditedCopyDialog::updateRule);
    connect(combinedButton, &QRadioButton::toggled, this, &SaveEditedCopyDialog::updateRule);
    connect(removeOnlyButton, &QRadioButton::toggled, this, &SaveEditedCopyDialog::updateRule);

    // Preselect the rule the preview was using; fall back to the first rule the
    // plan can actually satisfy.
    const bool hasRanges = request.segments.closedRangeCount(planKey()) > 0;
    const bool hasRemoved = !request.removed.isEmpty();
    CutRule initial = request.initialRule;
    if (!ruleAvailable(initial, hasRanges, hasRemoved)) {
        if (ruleAvailable(CutRule::KeepRangesMinusRemoved, hasRanges, hasRemoved))
            initial = CutRule::KeepRangesMinusRemoved;
        else if (ruleAvailable(CutRule::KeepRanges, hasRanges, hasRemoved))
            initial = CutRule::KeepRanges;
        else
            initial = CutRule::RemoveOnly;
    }
    currentRule = initial;
    switch (initial) {
    case CutRule::KeepRanges:
        keepRangesButton->setChecked(true);
        break;
    case CutRule::KeepRangesMinusRemoved:
        combinedButton->setChecked(true);
        break;
    case CutRule::RemoveOnly:
        removeOnlyButton->setChecked(true);
        break;
    }

    keepRangesButton->setEnabled(ruleAvailable(CutRule::KeepRanges, hasRanges, hasRemoved));
    combinedButton->setEnabled(ruleAvailable(CutRule::KeepRangesMinusRemoved, hasRanges, hasRemoved));
    removeOnlyButton->setEnabled(ruleAvailable(CutRule::RemoveOnly, hasRanges, hasRemoved));

    auto *wheelGuard = new WheelGuard(content);
    wheelGuard->watch(content);
}

QString SaveEditedCopyDialog::ruleLabel(CutRule rule) const
{
    switch (rule) {
    case CutRule::KeepRanges:
        return tr("Keep the in/out ranges only (ignore the removal marks)");
    case CutRule::KeepRangesMinusRemoved:
        return tr("Keep the in/out ranges and subtract the pages marked for removal");
    case CutRule::RemoveOnly:
        return tr("Remove the marked pages only (ignore the in/out ranges)");
    }
    return QString();
}

// The same rules, short enough for a combo box that lists several copies.
QString SaveEditedCopyDialog::shortRuleLabel(int rule)
{
    switch (static_cast<CutRule>(rule)) {
    case CutRule::KeepRanges:
        return tr("Ranges");
    case CutRule::KeepRangesMinusRemoved:
        return tr("Ranges − removed");
    case CutRule::RemoveOnly:
        return tr("Removed only");
    }
    return QString();
}

QString SaveEditedCopyDialog::copyLabel(const SavedCopy &copy) const
{
    const QString when = QDateTime::fromSecsSinceEpoch(copy.savedAt).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    return tr("%1 · %2 · %3 of %4 pages · %5")
            .arg(QFileInfo(copy.path).fileName(), shortRuleLabel(copy.rule))
            .arg(copy.keptPages)
            .arg(copy.sourcePages)
            .arg(when);
}

bool SaveEditedCopyDialog::exitAfterSave() const
{
    return exitAfterSaveBox != nullptr && exitAfterSaveBox->isChecked();
}

bool SaveEditedCopyDialog::inheritMetadata() const
{
    return inheritMetadataBox != nullptr && inheritMetadataBox->isChecked();
}

bool SaveEditedCopyDialog::inheritLists() const
{
    return inheritMetadata() && inheritListsBox != nullptr && inheritListsBox->isChecked();
}

QString SaveEditedCopyDialog::planKey() const
{
    return request.planPath.isEmpty() ? request.sourcePath : request.planPath;
}

Selection SaveEditedCopyDialog::selectionFor(CutRule rule) const
{
    return buildSelection(request.segments, request.removed, planKey(), request.totalPages, rule);
}

void SaveEditedCopyDialog::updateRule()
{
    if (combinedButton->isChecked())
        currentRule = CutRule::KeepRangesMinusRemoved;
    else if (removeOnlyButton->isChecked())
        currentRule = CutRule::RemoveOnly;
    else
        currentRule = CutRule::KeepRanges;

    currentSelection = selectionFor(currentRule);
    const bool nothingMarked = request.segments.closedRangeCount(planKey()) == 0 && request.removed.isEmpty();
    if (nothingMarked) {
        // The panel is also where the copies already saved are offered, so it opens
        // with nothing marked; the summary says what is missing instead of leaving
        // the reader with a rule error.
        summaryLabel->setText(tr("Nothing is marked yet: set the in and out points, or mark the pages to "
                                 "remove. The comparison below needs no marks."));
    } else if (currentSelection.valid) {
        summaryLabel->setText(tr("Keeps %1 of %2 pages and drops %3. The original file is not changed.")
                                      .arg(currentSelection.keep.size())
                                      .arg(request.totalPages)
                                      .arg(currentSelection.drop.size()));
    } else {
        summaryLabel->setText(tr("This rule cannot be used: %1").arg(currentSelection.error));
    }

    QStringList notes = currentSelection.warnings;
    if (!currentSelection.valid && !currentSelection.error.isEmpty()) {
        notes.prepend(currentSelection.error);
    }
    if (currentSelection.noOp) {
        notes.prepend(tr("This rule would keep every page, so there is nothing to write."));
    }
    ruleNoteLabel->setText(notes.join(QLatin1Char('\n')));
    ruleNoteLabel->setVisible(!notes.isEmpty());

    // The name preview owns the name part of the state, so recompute both.
    updatePreview();
}

void SaveEditedCopyDialog::setFormatNotesExpanded(bool expanded)
{
    if (formatDetailsButton != nullptr) {
        const QSignalBlocker blocker(formatDetailsButton);
        formatDetailsButton->setChecked(expanded);
        formatDetailsButton->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
    }
    if (formatDetailsLabel != nullptr) {
        formatDetailsLabel->setVisible(expanded);
    }
}

bool SaveEditedCopyDialog::formatNotesExpanded() const
{
    return formatDetailsButton != nullptr && formatDetailsButton->isChecked();
}

void SaveEditedCopyDialog::updatePreview()
{
    NameRequest name;
    name.directory = request.directory;
    name.pattern = patternEdit->text();
    name.sourcePath = request.sourcePath;
    // A rar/cb7/cbt book leaves as a .cbz: the writer only makes zips, and a
    // copy named .cbr would be a zip that lies about its container.
    name.outputSuffix = request.slicedPages ? QStringLiteral("cbz") : outputSuffixFor(request.sourcePath);
    name.metadata = request.metadata;
    name.totalPages = request.totalPages;
    name.removedPages = request.removed.size();

    const NameOutcome outcome = renderName(name);

    if (!outcome.valid) {
        namePath.clear();
        nameUsable = false;
        previewLabel->setText(tr("That name cannot be used: %1").arg(outcome.error));
        updateSaveButton();
        return;
    }

    namePath = outcome.path;
    QString text = QDir(request.directory).relativeFilePath(outcome.path);
    if (outcome.index > 1) {
        text = tr("%1 (the first free number)").arg(text);
    }
    if (outcome.overPathLimit) {
        text += QLatin1Char(' ') + tr("- too long for the file system, shorten the name");
    }
    if (!outcome.unknownTags.isEmpty()) {
        text += QLatin1Char(' ') + tr("- unknown tags: %1").arg(outcome.unknownTags.join(QStringLiteral(", ")));
    }
    previewLabel->setText(text);
    nameUsable = !outcome.overPathLimit;
    updateSaveButton();
}

// Every reason that can keep the button off, in one place: the format, the
// rule, the name.
void SaveEditedCopyDialog::updateSaveButton()
{
    if (saveButton == nullptr) {
        return;
    }
    saveButton->setEnabled(writable && nameUsable && !namePath.isEmpty() &&
                           currentSelection.valid && !currentSelection.noOp);
}

QString SaveEditedCopyDialog::pattern() const
{
    return patternEdit->text();
}

SavedCopyChoice SaveEditedCopyDialog::choice() const
{
    if (deleteButton->isChecked())
        return SavedCopyChoice::DeleteOriginal;
    if (keepBothButton->isChecked())
        return SavedCopyChoice::KeepBoth;
    return SavedCopyChoice::Compare;
}

int SaveEditedCopyDialog::rememberedAfterSaveChoice(SavedCopyChoice choice)
{
    if (choice == SavedCopyChoice::Compare)
        return int(SavedCopyChoice::Compare);
    // Keeping both is the fallback for the destructive choice and for anything
    // a stored setting might carry from an older version.
    return int(SavedCopyChoice::KeepBoth);
}

CutRule SaveEditedCopyDialog::rule() const
{
    return currentRule;
}

QList<int> SaveEditedCopyDialog::keepPages() const
{
    return currentSelection.keep;
}

void SaveEditedCopyDialog::accept()
{
    // The same gate as the button, checked again here: a dialog that is accepted
    // without it would write a name the file system refused.
    if (!writable || !nameUsable || namePath.isEmpty() || !currentSelection.valid || currentSelection.noOp) {
        return;
    }
    QDialog::accept();
}

} // namespace PageEdit
} // namespace YACReader
