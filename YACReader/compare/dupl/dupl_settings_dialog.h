#ifndef YACREADER_COMPARE_DUPL_SETTINGS_DIALOG_H
#define YACREADER_COMPARE_DUPL_SETTINGS_DIALOG_H

#include "dupl_settings.h"
#include "shortcuts_manager.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QRadioButton;
class QSpinBox;

namespace YACReader {
namespace Compare {
namespace Dupl {

// The parameters of the detection that a profile already decides. They are here, not in the
// panel, because a reader opens them once and never again: the three profiles are the tuning,
// and this dialog is for the case where none of them is close enough.
//
// The profile is the first row: choosing one fills in its values, and moving any of them turns
// the profile into Custom. The dialog edits a copy. OK clamps it once and hands it back; Cancel
// changes nothing. The red boxes, their sensitivity, the pen and the list mode stay in the
// panel: they are views of pairs that are already known, not what a pair is. The keys of the
// comparison are the other choice of the dialog: which of the two compare keys does what.
//
// The last choice is what a comparison that comes from the library does on its own: run the
// detection once both panes have their comic and land on the first pair. It is a behaviour of
// the window, so it travels by itself and not with the detection values.
class SettingsDialog : public QDialog
{
    Q_OBJECT
public:
    SettingsDialog(const Settings &settings, CompareKeysLayout compareKeys,
                   bool autoAnalyseFromLibrary, QWidget *parent = nullptr);

    Settings settings() const { return edited; }
    CompareKeysLayout compareKeysLayout() const { return compareKeys; }
    bool autoAnalyseFromLibraryEnabled() const { return autoAnalyseFromLibrary; }

private:
    void writeControls();
    void readControls();
    void updateThresholdRange();
    void markEdited();

    Settings edited;
    CompareKeysLayout compareKeys = CompareKeysLayout::ToggleAndSwitch;
    bool autoAnalyseFromLibrary = true;
    bool updating = false;

    QComboBox *profile = nullptr;
    QComboBox *algorithm = nullptr;
    QSpinBox *threshold = nullptr;
    QComboBox *reducedSize = nullptr;
    QSpinBox *ignoreFrame = nullptr;
    QCheckBox *ratioControl = nullptr;
    QCheckBox *sizeControl = nullptr;
    QCheckBox *typeControl = nullptr;
    QCheckBox *shiftSearch = nullptr;
    QSpinBox *ratioResolution = nullptr;
    QSpinBox *minimalSize = nullptr;
    QSpinBox *maximalSize = nullptr;
    QSpinBox *penThickness = nullptr;
    QRadioButton *keysToggle = nullptr;
    QRadioButton *keysEnter = nullptr;
    QCheckBox *autoAnalyse = nullptr;
};

}
}
}

#endif // YACREADER_COMPARE_DUPL_SETTINGS_DIALOG_H
