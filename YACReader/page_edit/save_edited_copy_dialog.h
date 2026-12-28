#ifndef YACREADER_SAVE_EDITED_COPY_DIALOG_H
#define YACREADER_SAVE_EDITED_COPY_DIALOG_H

#include "page_edit_plan.h"
#include "page_edit_plan_store.h"
#include "page_edit_writer.h"

#include <QDialog>
#include <QHash>
#include <QPixmap>
#include <QString>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QRadioButton;
class QToolButton;

namespace YACReader {
namespace PageEdit {

// What happens to the two files once the copy is written.
enum class SavedCopyChoice {
    // Keep both and open the copy beside the original, which is the one that
    // lets the user check what came out.
    Compare = 0,
    // Keep both, and stay on the original.
    KeepBoth = 1,
    // Move the original to the configured delete destination (the library trash or
    // the computer recycle bin) and stay on the copy.
    DeleteOriginal = 2,
};

struct SaveEditedCopyRequest {
    QString sourcePath;
    // The key the plan is stored under. It is the source path for a normal cut,
    // and the sliced key when the pages are the virtual pages of a webtoon.
    QString planPath;
    QString directory;
    QString pattern;
    // The copy is made from the sliced pages of a webtoon. The pages are
    // composed, written as PNG and cannot be compared page by page with the
    // original.
    bool slicedPages = false;
    QHash<QString, QString> metadata;
    int totalPages = 0;
    // The plan of the book. The dialog applies the rule the user picks to it.
    Segments segments;
    QSet<int> removed;
    // A few of the pages marked for removal, for the grid. They stay the same
    // whatever rule is picked: they are the pages the reader explicitly marked.
    QList<QPair<int, QPixmap>> thumbnails;
    // The archive entry name of each page, indexed like the pages themselves.
    // Empty when the caller could not list the archive; the grid then shows the
    // page number alone.
    QStringList pageNames;
    // The rule the preview was using, so saving while previewing does not
    // silently switch to another one.
    CutRule initialRule = CutRule::KeepRangesMinusRemoved;
    // Whether the "How the copy is written" note starts open. The window passes
    // the state it remembered, so the note stays the way the reader left it.
    bool formatNotesExpanded = false;
    // The copies saved from this book, newest first, with the rule that made each.
    // The panel offers them for comparison, so a reader who closed the report can
    // still find what came out.
    QList<SavedCopy> copies;
    // Whether the reader asked to leave cut mode once the copy is written.
    bool exitAfterSave = false;
    // The "after saving" choice last time: 0 compare, 1 keep both, 2 delete the
    // original. The destructive one is never remembered; the panel falls back to
    // keeping both when the stored value is not one of the safe two.
    int afterSaveChoice = 1;
    // page-edit: whether the original is a book of a library, so the copy can
    // take its record. False hides the inheritance choices: there is no record
    // to take outside a library.
    bool copyInLibrary = false;
    // The two inheritance choices, remembered between saves.
    bool inheritMetadata = true;
    bool inheritLists = false;
};

// The confirmation of a cut: what leaves the book, what the file will be
// called, which rule is applied and what happens to the original.
class SaveEditedCopyDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SaveEditedCopyDialog(const SaveEditedCopyRequest &request, QWidget *parent = nullptr);

    // Resolved against the pattern on screen, with the first free number.
    QString outputPath() const { return namePath; }
    QString pattern() const;
    SavedCopyChoice choice() const;
    CutRule rule() const;
    // The pages the selected rule keeps, sorted.
    QList<int> keepPages() const;
    const Selection &selection() const { return currentSelection; }
    // False for a folder comic, a PDF, an EPUB or any other container the
    // stored-zip writer cannot produce. The dialog says why and keeps its save
    // button disabled.
    bool canWrite() const { return writable; }
    // The state of the collapsible note, so the caller can remember it.
    bool formatNotesExpanded() const;
    // True when the reader asked to compare instead of writing: the dialog closed
    // without saving and the caller opens the comparison on `comparePath`.
    bool compareRequested() const { return compareInstead; }
    QString comparePath() const { return compareWith; }
    // The "leave cut mode once the copy is written" choice, remembered by the
    // window like the other settings of the panel.
    bool exitAfterSave() const;
    // The inheritance choices. The lists one only counts when the metadata one
    // is on, which is also how the panel enables it.
    bool inheritMetadata() const;
    bool inheritLists() const;
    // The value the window stores for the next panel: the comparison and
    // keeping both are remembered, moving the original to the trash is not.
    static int rememberedAfterSaveChoice(SavedCopyChoice choice);

private:
    void buildUi();
    void updatePreview();
    void updateRule();
    void updateSaveButton();
    void setFormatNotesExpanded(bool expanded);
    void accept() override;

    Selection selectionFor(CutRule rule) const;
    QString planKey() const;
    QString ruleLabel(CutRule rule) const;
    static QString shortRuleLabel(int rule);
    QString copyLabel(const SavedCopy &copy) const;

    SaveEditedCopyRequest request;
    QString namePath;
    QStringList nameNotes;
    Selection currentSelection;
    CutRule currentRule = CutRule::KeepRangesMinusRemoved;
    bool writable = false;
    bool nameUsable = false;

    QLineEdit *patternEdit = nullptr;
    QLabel *previewLabel = nullptr;
    QLabel *summaryLabel = nullptr;
    QLabel *ruleNoteLabel = nullptr;
    QLabel *fileLabel = nullptr;
    QLabel *formatDetailsLabel = nullptr;
    QToolButton *formatDetailsButton = nullptr;
    QComboBox *copiesBox = nullptr;
    QPushButton *compareNowButton = nullptr;
    QPushButton *pickButton = nullptr;
    QCheckBox *exitAfterSaveBox = nullptr;
    QCheckBox *inheritMetadataBox = nullptr;
    QCheckBox *inheritListsBox = nullptr;
    QListWidget *removedList = nullptr;
    bool compareInstead = false;
    QString compareWith;
    QRadioButton *keepRangesButton = nullptr;
    QRadioButton *combinedButton = nullptr;
    QRadioButton *removeOnlyButton = nullptr;
    QRadioButton *compareButton = nullptr;
    QRadioButton *keepBothButton = nullptr;
    QRadioButton *deleteButton = nullptr;
    QPushButton *saveButton = nullptr;
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_SAVE_EDITED_COPY_DIALOG_H
