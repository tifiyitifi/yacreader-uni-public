#ifndef YACREADER_SAVED_COPY_RESULT_DIALOG_H
#define YACREADER_SAVED_COPY_RESULT_DIALOG_H

#include <QDialog>
#include <QString>

class QLabel;

namespace YACReader {
namespace PageEdit {

// What the result dialog is asked to do once it closes. The window performs the
// action, so the dialog stays free of reader state.
enum class SavedCopyAction {
    None,
    OpenCopy,
    RevealInFolder,
    // Open the same-book comparison window on the original and the copy.
    Compare,
};

struct SavedCopyReport {
    QString sourcePath;
    QString outputPath;
    int keptPages = 0;
    int sourcePages = 0;
    qint64 bytes = 0;
    // False when nothing was written: the dialog then explains why and offers no
    // way to open a file that does not exist.
    bool ok = true;
    // Already translated: the sentence the window shows for a failure.
    QString failure;
    // One line about the library, e.g. "The library is updating its folder."
    QString libraryNote;
    // False once the original is gone (it was moved to the trash), because a
    // comparison then has nothing to put on the left.
    bool canCompare = true;
    // The copy was composed from the pages of a sliced webtoon. Its pages are
    // new images, so it is a comic of its own and is never compared page by
    // page with the original.
    bool slicedPages = false;
};

// The confirmation of a save. It exists because a disappearing notification was
// the only feedback before: the file name, the page count and the folder stay on
// screen until the reader closes it, with a way to open the copy, to show it in
// the file manager, or to compare it with the original.
class SavedCopyResultDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SavedCopyResultDialog(const SavedCopyReport &report, QWidget *parent = nullptr);

    SavedCopyAction chosenAction() const { return action; }
    // "12.3 MB" / "845 KB", for the report line.
    static QString formatBytes(qint64 bytes);

private:
    SavedCopyAction action = SavedCopyAction::None;
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_SAVED_COPY_RESULT_DIALOG_H
