#include "preview_rule_dialog.h"

#include <QDialogButtonBox>
#include <QFont>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace YACReader {
namespace PageEdit {

PreviewRuleDialog::PreviewRuleDialog(CutRule current, QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("previewRuleDialog"));
    setWindowTitle(tr("Preview cut"));
    setModal(true);

    auto *layout = new QVBoxLayout(this);

    auto *question = new QLabel(tr("Which pages should the preview show?"), this);
    QFont questionFont = question->font();
    questionFont.setBold(true);
    question->setFont(questionFont);
    layout->addWidget(question);

    auto *explanation = new QLabel(tr("The page flow stays complete. Only previous and next skip the pages the rule hides."), this);
    explanation->setWordWrap(true);
    layout->addWidget(explanation);

    keepRangesButton = new QRadioButton(tr("Keep the in/out ranges only (ignore the removal marks)"), this);
    keepRangesButton->setObjectName(QStringLiteral("previewRuleKeepRanges"));
    combinedButton = new QRadioButton(tr("Keep the in/out ranges and subtract the pages marked for removal"), this);
    combinedButton->setObjectName(QStringLiteral("previewRuleCombined"));
    removeOnlyButton = new QRadioButton(tr("Remove the marked pages only (ignore the in/out ranges)"), this);
    removeOnlyButton->setObjectName(QStringLiteral("previewRuleRemoveOnly"));
    layout->addWidget(keepRangesButton);
    layout->addWidget(combinedButton);
    layout->addWidget(removeOnlyButton);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setDefault(true);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    const auto choose = [this](CutRule rule) {
        selected = rule;
        keepRangesButton->setChecked(rule == CutRule::KeepRanges);
        combinedButton->setChecked(rule == CutRule::KeepRangesMinusRemoved);
        removeOnlyButton->setChecked(rule == CutRule::RemoveOnly);
    };
    connect(keepRangesButton, &QRadioButton::toggled, this, [this, choose](bool checked) {
        if (checked) {
            choose(CutRule::KeepRanges);
        }
    });
    connect(combinedButton, &QRadioButton::toggled, this, [this, choose](bool checked) {
        if (checked) {
            choose(CutRule::KeepRangesMinusRemoved);
        }
    });
    connect(removeOnlyButton, &QRadioButton::toggled, this, [this, choose](bool checked) {
        if (checked) {
            choose(CutRule::RemoveOnly);
        }
    });

    const CutRule start = current == CutRule::KeepRanges || current == CutRule::RemoveOnly
            ? current
            : CutRule::KeepRangesMinusRemoved;
    choose(start);
    adjustSize();
}

} // namespace PageEdit
} // namespace YACReader
