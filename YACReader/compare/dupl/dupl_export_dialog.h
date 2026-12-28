#ifndef YACREADER_COMPARE_DUPL_EXPORT_DIALOG_H
#define YACREADER_COMPARE_DUPL_EXPORT_DIALOG_H

#include "dupl_export_settings.h"

#include <QDialog>
#include <QString>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QRadioButton;
class QTabWidget;
class QWidget;

namespace YACReader {
namespace Compare {
namespace Dupl {

class MergePreviewModel;
class MergePreviewView;

// What the export dialog is told before it opens: the two files, how many pages each book has,
// and how many of those pages the two content rules would keep. The dialog never reads the
// session; it only turns the reader's choices into export settings and resolved targets.
struct ExportDialogPlan {
    QString leftPath;
    int leftPages = 0;
    int leftSaved = 0;
    int leftKept = 0;
    QString rightPath;
    int rightPages = 0;
    int rightSaved = 0;
    int rightKept = 0;
    bool anyPdf = false;
};

// The export dialog of the marked pages. The export produces one archive (merged) or two
// (separate): the number of archives decides how many settings pages are shown, with two tabs
// for left and right and one tab for the merged archive. All three pages use the same two
// fields (folder and file name) and keep independent values, persisted by the window.
class ExportDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ExportDialog(const ExportDialogPlan &plan, const ExportPreferences &preferences = ExportPreferences(),
                          QWidget *parent = nullptr, MergePreviewModel *previewModelArg = nullptr);

    ExportPreferences preferences() const { return current; }
    MergePreviewView *previewView() const { return previewWidget; }
    ExportLayout exportLayout() const { return current.layout; }
    ExportContent exportContent() const { return current.content; }

    bool deleteLeft() const;
    bool deleteRight() const;

    // The folder and file name the chosen slot will use after defaults and the missing ".cbz"
    // are applied. An empty slot for the current layout still answers its own settings page.
    QString targetDirectory(ExportSlot slot) const;
    QString targetFileName(ExportSlot slot) const;

private:
    void buildPage(ExportSlot slot);
    void rebuildTabs();
    void syncEditors();
    void updatePreview();
    void updateState();

    bool slotIsActive(ExportSlot slot) const;
    bool sideIsExported(bool leftSide) const;
    int selectedCount(ExportSlot slot) const;
    int pageCount(ExportSlot slot) const;
    QString defaultDirectory(ExportSlot slot) const;
    QString defaultFileName(ExportSlot slot) const;

    ExportDialogPlan plan;
    ExportPreferences current;
    MergePreviewModel *previewModel = nullptr;
    MergePreviewView *previewWidget = nullptr;
    bool syncing = false;

    QRadioButton *layoutMerged = nullptr;
    QRadioButton *layoutSeparate = nullptr;
    QRadioButton *contentSavedOnly = nullptr;
    QRadioButton *contentNotDeleted = nullptr;
    QLabel *summary = nullptr;
    QLabel *warning = nullptr;
    QLabel *details = nullptr;
    QLabel *retain = nullptr;
    QTabWidget *tabs = nullptr;
    QWidget *pages[3] = { nullptr, nullptr, nullptr };
    QLineEdit *folderEdits[3] = { nullptr, nullptr, nullptr };
    QPlainTextEdit *fileNameEdits[3] = { nullptr, nullptr, nullptr };
    QWidget *targetBoxes[3] = { nullptr, nullptr, nullptr };
    QLabel *targetMarkers[3] = { nullptr, nullptr, nullptr };
    QLabel *targetDirectories[3] = { nullptr, nullptr, nullptr };
    QLabel *targetNames[3] = { nullptr, nullptr, nullptr };
    QLabel *targetExtensions[3] = { nullptr, nullptr, nullptr };
    QLabel *targetMessages[3] = { nullptr, nullptr, nullptr };
    QCheckBox *deleteLeftBox = nullptr;
    QCheckBox *deleteRightBox = nullptr;
    QPushButton *exportButton = nullptr;
};

}
}
}

#endif // YACREADER_COMPARE_DUPL_EXPORT_DIALOG_H
