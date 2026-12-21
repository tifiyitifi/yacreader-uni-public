#ifndef YACREADER_COMPARE_DUPL_MERGE_DIALOG_H
#define YACREADER_COMPARE_DUPL_MERGE_DIALOG_H

#include <QDialog>
#include <QString>

class QCheckBox;
class QLabel;
class QRadioButton;

namespace YACReader {
namespace Compare {
namespace Dupl {

// What a merge will write and what it will do with the two originals. The sides are the panes,
// not the books: the file names the user sees are the ones on screen, left and right.
struct MergePlan {
    QString leftPath;
    int leftKept = 0;
    int leftPages = 0;
    QString rightPath;
    int rightKept = 0;
    int rightPages = 0;
    bool leftIsBookA = true;
    bool anyPdf = false;
};

// The confirmation of the merge. It is built from scratch for every merge and it remembers
// nothing: the two checkboxes start unchecked, so the originals are kept unless the user asks
// for a deletion for this one merge. There is one line per side, with the file that would go,
// and the line under them says what "kept" means, whatever the reader did last time.
//
// The folder is chosen here as well, because the two comics need not live together: when they
// do not, the dialog says where each one is and starts on the folder of the first book, which
// is where the merge used to write. When they do, there is nothing to choose and the dialog
// only says which folder that is.
class MergeDialog : public QDialog
{
    Q_OBJECT
public:
    explicit MergeDialog(const MergePlan &plan, QWidget *parent = nullptr);

    bool deleteLeft() const;
    bool deleteRight() const;
    // The folder the new comic is written to: the one chosen in the dialog, or the folder both
    // comics already share.
    QString targetDirectory() const { return chosenDirectory; }

private:
    void updateTargetFile();

    QString leftDirectory;
    QString rightDirectory;
    QString chosenDirectory;
    QString leftPath;
    QString rightPath;
    QLabel *targetName = nullptr;
    QCheckBox *deleteLeftBox = nullptr;
    QCheckBox *deleteRightBox = nullptr;
    QRadioButton *folderLeft = nullptr;
    QRadioButton *folderRight = nullptr;
};

}
}
}

#endif // YACREADER_COMPARE_DUPL_MERGE_DIALOG_H
