#include "dupl_merge_dialog.h"

#include "dupl_merge.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

QString fileNameOf(const QString &path)
{
    return QFileInfo(path).fileName();
}

// The paths are the point of the dialog, so they are shown the way the file manager spells
// them: a Windows reader knows what to do with the backslashes.
QString nativePath(const QString &path)
{
    return QDir::toNativeSeparators(path);
}

}

MergeDialog::MergeDialog(const MergePlan &plan, QWidget *parent)
    : QDialog(parent),
      leftDirectory(QFileInfo(plan.leftPath).absolutePath()),
      rightDirectory(QFileInfo(plan.rightPath).absolutePath()),
      leftPath(plan.leftPath),
      rightPath(plan.rightPath)
{
    const bool sameDirectory = QFileInfo(leftDirectory) == QFileInfo(rightDirectory);
    // The merge used to write next to the first book, so that is where the dialog starts when
    // the two folders differ; it is also the only answer when they are the same folder.
    chosenDirectory = (sameDirectory || plan.leftIsBookA) ? leftDirectory : rightDirectory;

    setObjectName(QStringLiteral("duplMergeDialog"));
    setWindowTitle(tr("Merge the two comics"));
    setModal(true);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(10);

    // What will be written, with the name it will have: the file is named after both books, so
    // the user can find it before pressing Merge. The name follows the folder when that is
    // chosen below, because a file with the same name may already be there.
    targetName = new QLabel(this);
    targetName->setObjectName(QStringLiteral("duplMergeTarget"));
    targetName->setWordWrap(true);
    QFont targetFont = targetName->font();
    targetFont.setBold(true);
    targetName->setFont(targetFont);
    layout->addWidget(targetName);
    updateTargetFile();

    // Where it is written. Two comics can be in different folders, even in different libraries,
    // and the new file can go with either of them; when they share a folder there is nothing
    // to ask and the line is only a reminder of where the file will land.
    if (sameDirectory) {
        auto *folder = new QLabel(tr("Folder: %1").arg(nativePath(leftDirectory)), this);
        folder->setObjectName(QStringLiteral("duplMergeFolder"));
        folder->setWordWrap(true);
        folder->setFocusPolicy(Qt::NoFocus);
        folder->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(folder);
    } else {
        auto *folderGroup = new QGroupBox(tr("Folder of the new comic"), this);
        folderGroup->setObjectName(QStringLiteral("duplMergeFolderGroup"));
        auto *folderLayout = new QVBoxLayout(folderGroup);
        folderLayout->setContentsMargins(8, 8, 8, 6);
        folderLayout->setSpacing(4);

        folderLeft = new QRadioButton(tr("Left comic's folder"), folderGroup);
        folderLeft->setObjectName(QStringLiteral("duplMergeFolderLeft"));
        folderRight = new QRadioButton(tr("Right comic's folder"), folderGroup);
        folderRight->setObjectName(QStringLiteral("duplMergeFolderRight"));

        auto *paths = new QLabel(tr("Left: %1\nRight: %2")
                                         .arg(nativePath(leftDirectory), nativePath(rightDirectory)),
                                 folderGroup);
        paths->setObjectName(QStringLiteral("duplMergeFolderPaths"));
        paths->setWordWrap(true);
        paths->setFocusPolicy(Qt::NoFocus);
        paths->setTextInteractionFlags(Qt::TextSelectableByMouse);

        folderLayout->addWidget(folderLeft);
        folderLayout->addWidget(folderRight);
        folderLayout->addWidget(paths);
        layout->addWidget(folderGroup);

        folderLeft->setChecked(plan.leftIsBookA);
        folderRight->setChecked(!plan.leftIsBookA);
        connect(folderLeft, &QRadioButton::toggled, this, [this](bool checked) {
            if (!checked)
                return;
            chosenDirectory = leftDirectory;
            updateTargetFile();
        });
        connect(folderRight, &QRadioButton::toggled, this, [this](bool checked) {
            if (!checked)
                return;
            chosenDirectory = rightDirectory;
            updateTargetFile();
        });
    }

    // One line per side, in the order the panes show them: the file that would go, how much of
    // it survives, and the choice about it. The file names are the point of the dialog.
    auto *sides = new QGridLayout;
    sides->setContentsMargins(0, 0, 0, 0);
    sides->setHorizontalSpacing(8);
    sides->setVerticalSpacing(6);

    const auto addSide = [&sides, this](int row, const QString &side, const QString &path, int kept, int pages) {
        auto *sideLabel = new QLabel(side, this);
        sideLabel->setFocusPolicy(Qt::NoFocus);
        sides->addWidget(sideLabel, row, 0);

        auto *fileLabel = new QLabel(tr("%1 \u2014 %2 of %3 pages kept").arg(fileNameOf(path)).arg(kept).arg(pages), this);
        fileLabel->setObjectName(row == 0 ? QStringLiteral("duplMergeLeftName")
                                          : QStringLiteral("duplMergeRightName"));
        fileLabel->setWordWrap(true);
        fileLabel->setFocusPolicy(Qt::NoFocus);
        fileLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        sides->addWidget(fileLabel, row, 1);

        auto *check = new QCheckBox(row == 0 ? tr("Delete the left file after the merge")
                                             : tr("Delete the right file after the merge"),
                                    this);
        check->setObjectName(row == 0 ? QStringLiteral("duplMergeDeleteLeft")
                                      : QStringLiteral("duplMergeDeleteRight"));
        // The originals are kept unless the user says otherwise, for this merge only.
        check->setChecked(false);
        if (row == 0)
            deleteLeftBox = check;
        else
            deleteRightBox = check;
        sides->addWidget(check, row, 2);
    };

    addSide(0, tr("Left"), plan.leftPath, plan.leftKept, plan.leftPages);
    addSide(1, tr("Right"), plan.rightPath, plan.rightKept, plan.rightPages);
    sides->setColumnStretch(1, 1);
    layout->addLayout(sides);

    const int kept = plan.leftKept + plan.rightKept;
    const int pages = plan.leftPages + plan.rightPages;
    auto *summary = new QLabel(tr("%1 pages in all, %2 discarded.").arg(kept).arg(pages - kept), this);
    summary->setObjectName(QStringLiteral("duplMergeSummary"));
    summary->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(summary);

    QString order = tr("Each group is ordered around its locked pair: earlier pages first, then "
                       "later ones, and the left page of a pair before the right one.");
    order += QLatin1Char('\n') + (plan.leftIsBookA ? tr("A is on the left, so its pages come first inside a pair; swapping the panes swaps that order.") : tr("B is on the left, so its pages come first inside a pair; swapping the panes swaps that order."));
    if (plan.anyPdf)
        order += QLatin1Char('\n') + tr("A PDF page is merged as the image the reader rendered: the new file is a comic, not a PDF.");

    auto *details = new QLabel(order, this);
    details->setObjectName(QStringLiteral("duplMergeDetails"));
    details->setWordWrap(true);
    details->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(details);

    // The handling of the old files, spelled out every time: the dialog does not remember a
    // choice, and the line says what happens when nothing is checked.
    auto *retain = new QLabel(tr("Both originals are kept by default. A checked file is deleted after the merge, "
                                 "through the library's deletion policy (trash or permanent)."),
                              this);
    retain->setObjectName(QStringLiteral("duplMergeRetainHint"));
    retain->setWordWrap(true);
    retain->setFocusPolicy(Qt::NoFocus);
    retain->setProperty("role", QStringLiteral("hint"));
    layout->addWidget(retain);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    buttons->setObjectName(QStringLiteral("duplMergeButtons"));
    QPushButton *merge = buttons->addButton(tr("Merge"), QDialogButtonBox::AcceptRole);
    merge->setObjectName(QStringLiteral("duplMergeAccept"));
    merge->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

void MergeDialog::updateTargetFile()
{
    if (targetName == nullptr)
        return;

    const QString file = mergedFilePathIn(chosenDirectory, leftPath, rightPath);
    targetName->setText(tr("New file: %1").arg(QFileInfo(file).fileName()));
}

bool MergeDialog::deleteLeft() const
{
    return deleteLeftBox != nullptr && deleteLeftBox->isChecked();
}

bool MergeDialog::deleteRight() const
{
    return deleteRightBox != nullptr && deleteRightBox->isChecked();
}

}
}
}
