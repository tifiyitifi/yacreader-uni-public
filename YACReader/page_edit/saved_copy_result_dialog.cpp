#include "saved_copy_result_dialog.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace YACReader {
namespace PageEdit {

SavedCopyResultDialog::SavedCopyResultDialog(const SavedCopyReport &report, QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("savedCopyResultDialog"));
    setWindowTitle(report.ok ? tr("Copy saved") : tr("The copy was not written"));
    setWindowModality(Qt::WindowModal);
    setMinimumWidth(460);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 12);
    root->setSpacing(8);

    auto *title = new QLabel(report.ok ? tr("The cut was saved as a new file.") : report.failure, this);
    title->setObjectName(QStringLiteral("savedCopyResultTitle"));
    title->setWordWrap(true);
    if (!report.ok) {
        // Danger red, not the removal colour of the cut marks: the report warns
        // about the file that was written, not about a page mark.
        title->setStyleSheet(QStringLiteral("QLabel { background: rgba(198, 40, 40, 0.18);"
                                            " border: 1px solid rgba(198, 40, 40, 0.65);"
                                            " border-radius: 4px; padding: 8px; }"));
    }
    root->addWidget(title);

    if (report.ok) {
        auto *name = new QLabel(QFileInfo(report.outputPath).fileName(), this);
        name->setObjectName(QStringLiteral("savedCopyResultName"));
        name->setWordWrap(true);
        name->setTextInteractionFlags(Qt::TextSelectableByMouse);
        QFont nameFont = name->font();
        nameFont.setBold(true);
        nameFont.setPointSizeF(nameFont.pointSizeF() * 1.15);
        name->setFont(nameFont);
        root->addWidget(name);

        auto *pages = new QLabel(tr("Kept %1 of %2 pages — %3")
                                         .arg(report.keptPages)
                                         .arg(report.sourcePages)
                                         .arg(formatBytes(report.bytes)),
                                 this);
        pages->setObjectName(QStringLiteral("savedCopyResultPages"));
        pages->setWordWrap(true);
        root->addWidget(pages);

        auto *folder = new QLabel(tr("Folder: %1").arg(QDir::toNativeSeparators(QFileInfo(report.outputPath).absolutePath())), this);
        folder->setObjectName(QStringLiteral("savedCopyResultFolder"));
        folder->setWordWrap(true);
        folder->setTextInteractionFlags(Qt::TextSelectableByMouse);
        QFont folderFont = folder->font();
        folderFont.setPointSizeF(folderFont.pointSizeF() * 0.92);
        folder->setFont(folderFont);
        root->addWidget(folder);

        if (report.slicedPages) {
            auto *sliced = new QLabel(tr("The pages were composed from the slices you browsed. This copy is a "
                                         "comic of its own and cannot be compared page by page with the original."),
                                      this);
            sliced->setObjectName(QStringLiteral("savedCopyResultSlicedNote"));
            sliced->setWordWrap(true);
            root->addWidget(sliced);
        }

        if (!report.libraryNote.isEmpty()) {
            auto *library = new QLabel(report.libraryNote, this);
            library->setObjectName(QStringLiteral("savedCopyResultLibrary"));
            library->setWordWrap(true);
            root->addWidget(library);
        }
    }

    auto *buttons = new QDialogButtonBox(this);
    if (report.ok) {
        auto *open = buttons->addButton(tr("Open copy"), QDialogButtonBox::AcceptRole);
        open->setObjectName(QStringLiteral("savedCopyResultOpen"));
        open->setDefault(true);
        QPushButton *compare = nullptr;
        if (report.canCompare) {
            // The window that compares the original and the copy page by page,
            // not the reader's general two-comic view.
            compare = buttons->addButton(tr("Compare with the original"), QDialogButtonBox::ActionRole);
            compare->setObjectName(QStringLiteral("savedCopyResultCompare"));
        }
        auto *reveal = buttons->addButton(tr("Show in folder"), QDialogButtonBox::ActionRole);
        reveal->setObjectName(QStringLiteral("savedCopyResultReveal"));
        auto *close = buttons->addButton(tr("Close"), QDialogButtonBox::RejectRole);
        close->setObjectName(QStringLiteral("savedCopyResultClose"));

        connect(open, &QPushButton::clicked, this, [this] {
            action = SavedCopyAction::OpenCopy;
            accept();
        });
        if (compare != nullptr) {
            connect(compare, &QPushButton::clicked, this, [this] {
                action = SavedCopyAction::Compare;
                accept();
            });
        }
        connect(reveal, &QPushButton::clicked, this, [this] {
            action = SavedCopyAction::RevealInFolder;
            accept();
        });
        connect(close, &QPushButton::clicked, this, &QDialog::reject);
    } else {
        auto *close = buttons->addButton(tr("Close"), QDialogButtonBox::RejectRole);
        close->setObjectName(QStringLiteral("savedCopyResultClose"));
        close->setDefault(true);
        connect(close, &QPushButton::clicked, this, &QDialog::reject);
    }
    root->addWidget(buttons);
}

QString SavedCopyResultDialog::formatBytes(qint64 bytes)
{
    const double value = double(bytes);
    if (bytes >= 1024ll * 1024 * 1024) {
        return tr("%1 GB").arg(value / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
    }
    if (bytes >= 1024 * 1024) {
        return tr("%1 MB").arg(value / (1024.0 * 1024.0), 0, 'f', 1);
    }
    if (bytes >= 1024) {
        return tr("%1 KB").arg(value / 1024.0, 0, 'f', 0);
    }
    return tr("%1 bytes").arg(bytes);
}

} // namespace PageEdit
} // namespace YACReader
