#ifndef YACREADER_PAGE_EDIT_PREVIEW_RULE_DIALOG_H
#define YACREADER_PAGE_EDIT_PREVIEW_RULE_DIALOG_H

#include "page_edit/page_edit_plan.h"

#include <QDialog>

class QRadioButton;

namespace YACReader {
namespace PageEdit {

// The question the preview asks every time it is turned on: which pages the
// reader wants to see, out of the plan this book carries. The three answers are
// the three cut rules, so the preview and the save speak the same language.
//
// The dialog is not modal through exec(): the window opens it with open() so the
// reader can still see the page it is asking about, and the answer arrives as
// accepted() / rejected(). Its default is the rule this book was last previewed
// or saved with; the plan store remembers it per comic.
class PreviewRuleDialog : public QDialog
{
    Q_OBJECT
public:
    explicit PreviewRuleDialog(CutRule current, QWidget *parent = nullptr);

    CutRule rule() const { return selected; }

private:
    QRadioButton *keepRangesButton = nullptr;
    QRadioButton *combinedButton = nullptr;
    QRadioButton *removeOnlyButton = nullptr;
    CutRule selected = CutRule::KeepRangesMinusRemoved;
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_PREVIEW_RULE_DIALOG_H
