#include "dupl_settings_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

QSpinBox *makeSpin(QWidget *parent, int minimum, int maximum, const QString &objectName,
                   const QString &suffix = QString())
{
    auto *spin = new QSpinBox(parent);
    spin->setRange(minimum, maximum);
    spin->setObjectName(objectName);
    spin->setKeyboardTracking(false);
    if (!suffix.isEmpty())
        spin->setSuffix(suffix);
    return spin;
}

}

SettingsDialog::SettingsDialog(const Settings &settings, CompareKeysLayout compareKeys,
                               bool autoAnalyseFromLibrary, QWidget *parent)
    : QDialog(parent), edited(settings), compareKeys(compareKeys), autoAnalyseFromLibrary(autoAnalyseFromLibrary)
{
    setObjectName(QStringLiteral("duplSettingsDialog"));
    setWindowTitle(tr("Comparison settings"));
    setModal(true);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(10);

    // The profile is the whole tuning for most readers: it comes first, and the parameters
    // under it are what it fills in.
    auto *profileRow = new QHBoxLayout;
    profileRow->setContentsMargins(0, 0, 0, 0);
    profileRow->setSpacing(8);
    profileRow->addWidget(new QLabel(tr("Profile"), this), 0, Qt::AlignVCenter);

    profile = new QComboBox(this);
    profile->setObjectName(QStringLiteral("duplSettingsProfile"));
    profile->addItem(tr("AntiDupl"), static_cast<int>(Preset::AntiDupl));
    profile->addItem(tr("Manga (recommended)"), static_cast<int>(Preset::Manga));
    profile->addItem(tr("Custom"), static_cast<int>(Preset::Custom));
    profile->setToolTip(tr("AntiDupl: pages that are almost the same image. "
                           "Manga: different editions, scans or translations. "
                           "Custom: your own parameters, as soon as one of them is moved."));
    profileRow->addWidget(profile, 1);
    layout->addLayout(profileRow);

    auto *detection = new QGroupBox(tr("Detection"), this);
    auto *fields = new QFormLayout(detection);
    fields->setContentsMargins(8, 8, 8, 6);
    fields->setSpacing(6);

    algorithm = new QComboBox(detection);
    algorithm->addItem(tr("Squared sum"));
    algorithm->addItem(tr("SSIM"));
    algorithm->setObjectName(QStringLiteral("duplSettingsAlgorithm"));
    fields->addRow(tr("Algorithm"), algorithm);

    threshold = makeSpin(detection, 0, 15, QStringLiteral("duplSettingsThreshold"));
    fields->addRow(tr("Threshold"), threshold);

    reducedSize = new QComboBox(detection);
    for (int side : { 16, 32, 64, 128 })
        reducedSize->addItem(tr("%1 px").arg(side), side);
    reducedSize->setObjectName(QStringLiteral("duplSettingsReducedSize"));
    fields->addRow(tr("Reduced image"), reducedSize);

    ignoreFrame = makeSpin(detection, 0, 12, QStringLiteral("duplSettingsIgnoreFrame"), tr(" %"));
    fields->addRow(tr("Ignore frame"), ignoreFrame);

    ratioResolution = makeSpin(detection, 8, 128, QStringLiteral("duplSettingsRatioResolution"));
    fields->addRow(tr("Ratio precision"), ratioResolution);

    minimalSize = makeSpin(detection, 0, 8196, QStringLiteral("duplSettingsMinSize"), tr(" px"));
    fields->addRow(tr("Smallest page"), minimalSize);

    maximalSize = makeSpin(detection, 0, 8196, QStringLiteral("duplSettingsMaxSize"), tr(" px"));
    fields->addRow(tr("Largest page"), maximalSize);

    ratioControl = new QCheckBox(tr("Same proportions"), detection);
    ratioControl->setObjectName(QStringLiteral("duplSettingsRatio"));
    sizeControl = new QCheckBox(tr("Same size"), detection);
    sizeControl->setObjectName(QStringLiteral("duplSettingsSize"));
    typeControl = new QCheckBox(tr("Same type"), detection);
    typeControl->setObjectName(QStringLiteral("duplSettingsType"));
    auto *checks = new QHBoxLayout;
    checks->setContentsMargins(0, 0, 0, 0);
    checks->setSpacing(10);
    checks->addWidget(ratioControl);
    checks->addWidget(sizeControl);
    checks->addWidget(typeControl);
    checks->addStretch(1);
    fields->addRow(QString(), checks);

    // A tolerance, not a gate: a page cropped or margined a little is looked at again before
    // it is dropped, and nothing that the direct comparison accepts changes.
    shiftSearch = new QCheckBox(tr("Tolerate a small crop or margin"), detection);
    shiftSearch->setObjectName(QStringLiteral("duplSettingsShiftSearch"));
    shiftSearch->setToolTip(tr("A page that was cropped or scanned with a different margin moves "
                               "the thumbnail by a pixel or two. When the direct comparison is only "
                               "just over the threshold, the pair is measured again at those small "
                               "offsets, which keeps a slightly different crop paired. It only adds "
                               "pairs: the difference of a pair that was found without it does not "
                               "change."));
    fields->addRow(QString(), shiftSearch);

    layout->addWidget(detection);

    auto *boxes = new QGroupBox(tr("Red boxes"), this);
    auto *boxFields = new QFormLayout(boxes);
    boxFields->setContentsMargins(8, 8, 8, 6);
    penThickness = makeSpin(boxes, 1, 20, QStringLiteral("duplSettingsPen"));
    boxFields->addRow(tr("Line thickness"), penThickness);
    layout->addWidget(boxes);

    // The two compare keys keep their bindings; this says what pressing them does. The labels
    // spell out the keys the user really has, so a rebound key reads correctly here.
    auto *keys = new QGroupBox(tr("Compare keys"), this);
    auto *keysLayout = new QVBoxLayout(keys);
    keysLayout->setContentsMargins(8, 8, 8, 6);
    keysLayout->setSpacing(6);

    const auto shortcutName = [](const char *id) {
        const QString key = ShortcutsManager::getShortcutsManager().getShortcut(QString::fromLatin1(id));
        return key.isEmpty() ? QStringLiteral("-") : key;
    };
    const QString opensKey = shortcutName(COMPARE_MARK_ACTION_Y);
    const QString leavesKey = shortcutName(COMPARE_EXIT_ACTION_Y);

    keysToggle = new QRadioButton(tr("%1 opens or closes the comparison; %2 switches the pane")
                                          .arg(opensKey, leavesKey),
                                  keys);
    keysToggle->setObjectName(QStringLiteral("duplSettingsKeysToggle"));
    keysToggle->setToolTip(tr("One key opens the two panes and closes them again; the other one "
                              "moves the keyboard between them."));
    keysEnter = new QRadioButton(tr("%1 opens the comparison and then switches the pane; %2 closes it")
                                         .arg(opensKey, leavesKey),
                                 keys);
    keysEnter->setObjectName(QStringLiteral("duplSettingsKeysEnter"));
    keysEnter->setToolTip(tr("The key that opens the comparison gives the keyboard to the other "
                             "pane when pressed again; the other one leaves the view."));
    keysLayout->addWidget(keysToggle);
    keysLayout->addWidget(keysEnter);
    layout->addWidget(keys);

    // What a comparison that comes from the library does by itself. The panel shows the run and
    // its progress, so the reader can keep reading while it happens; this only says whether it
    // starts at all.
    auto *opening = new QGroupBox(tr("When a comparison opens"), this);
    auto *openingLayout = new QVBoxLayout(opening);
    openingLayout->setContentsMargins(8, 8, 8, 6);
    autoAnalyse = new QCheckBox(tr("From the library: analyse the duplicate pages and land on the first pair"), opening);
    autoAnalyse->setObjectName(QStringLiteral("duplSettingsAutoAnalyse"));
    autoAnalyse->setToolTip(tr("Both panes open at once; the detection runs in the background and the "
                               "panel shows its progress. When it finds pairs, the panes move to the first "
                               "one. The cancel button of the panel skips the run for this comparison only."));
    openingLayout->addWidget(autoAnalyse);
    layout->addWidget(opening);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->setObjectName(QStringLiteral("duplSettingsButtons"));
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        readControls();
        // One clamp, on the way out: the window already runs the same clamp, and a value the
        // dialog had no range for cannot leave it.
        edited.clamp();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    // The profile is a shortcut for the values under it: choosing one fills them in, and
    // moving any of them is the reader saying the profile no longer fits.
    connect(profile, &QComboBox::currentIndexChanged, this, [this](int) {
        if (updating)
            return;

        const auto preset = static_cast<Preset>(profile->currentData().toInt());
        edited.preset = preset;
        if (preset == Preset::Custom)
            return;

        // The two views survive a profile change: they say how the pairs are shown, not what
        // a pair is.
        const ViewMode mode = edited.viewMode;
        const bool boxes = edited.highlightEnabled;
        edited = presetSettings(preset);
        edited.viewMode = mode;
        edited.highlightEnabled = boxes;
        writeControls();
    });

    for (QSpinBox *spin : { threshold, ignoreFrame, ratioResolution, minimalSize, maximalSize, penThickness })
        connect(spin, &QSpinBox::valueChanged, this, &SettingsDialog::markEdited);
    for (QComboBox *combo : { algorithm, reducedSize })
        connect(combo, &QComboBox::currentIndexChanged, this, &SettingsDialog::markEdited);
    for (QCheckBox *check : { ratioControl, sizeControl, typeControl, shiftSearch })
        connect(check, &QCheckBox::toggled, this, &SettingsDialog::markEdited);

    // Switching the algorithm changes the scale of the threshold: each keeps its own value,
    // as the profile does, instead of being converted and finding nothing.
    connect(algorithm, &QComboBox::currentIndexChanged, this, [this](int) {
        if (updating)
            return;
        readControls();
        edited.algorithm = algorithm->currentIndex() == 1 ? Algorithm::Ssim : Algorithm::SquaredSum;
        updateThresholdRange();
    });

    writeControls();
}

void SettingsDialog::markEdited()
{
    if (updating)
        return;

    // One value moved is enough: the profile no longer describes these parameters, and the
    // combo says so before OK is pressed.
    if (edited.preset == Preset::Custom)
        return;

    edited.preset = Preset::Custom;
    const QSignalBlocker blocker(profile);
    const int custom = profile->findData(static_cast<int>(Preset::Custom));
    if (custom >= 0)
        profile->setCurrentIndex(custom);
}

void SettingsDialog::writeControls()
{
    updating = true;
    const int presetIndex = profile->findData(static_cast<int>(edited.preset));
    profile->setCurrentIndex(presetIndex >= 0 ? presetIndex : profile->count() - 1);
    algorithm->setCurrentIndex(edited.algorithm == Algorithm::Ssim ? 1 : 0);
    threshold->setRange(0, edited.algorithm == Algorithm::Ssim ? 50 : 15);
    threshold->setValue(edited.threshold());
    const int index = reducedSize->findData(edited.reducedImageSize);
    reducedSize->setCurrentIndex(index >= 0 ? index : 1);
    ignoreFrame->setValue(edited.ignoreFrameWidth);
    ratioResolution->setValue(edited.ratioResolution);
    minimalSize->setValue(edited.minimalImageSize);
    maximalSize->setValue(edited.maximalImageSize);
    ratioControl->setChecked(edited.ratioControl);
    sizeControl->setChecked(edited.sizeControl);
    typeControl->setChecked(edited.typeControl);
    shiftSearch->setChecked(edited.shiftSearch);
    penThickness->setValue(edited.penThickness);
    keysToggle->setChecked(compareKeys == CompareKeysLayout::ToggleAndSwitch);
    keysEnter->setChecked(compareKeys == CompareKeysLayout::SwitchAndExit);
    autoAnalyse->setChecked(autoAnalyseFromLibrary);
    updating = false;
}

void SettingsDialog::readControls()
{
    if (updating)
        return;

    edited.algorithm = algorithm->currentIndex() == 1 ? Algorithm::Ssim : Algorithm::SquaredSum;
    edited.setThreshold(threshold->value());
    edited.reducedImageSize = reducedSize->currentData().toInt();
    edited.ignoreFrameWidth = ignoreFrame->value();
    edited.ratioResolution = ratioResolution->value();
    edited.minimalImageSize = minimalSize->value();
    edited.maximalImageSize = maximalSize->value();
    edited.ratioControl = ratioControl->isChecked();
    edited.sizeControl = sizeControl->isChecked();
    edited.typeControl = typeControl->isChecked();
    edited.shiftSearch = shiftSearch->isChecked();
    edited.penThickness = penThickness->value();
    compareKeys = keysEnter->isChecked() ? CompareKeysLayout::SwitchAndExit
                                         : CompareKeysLayout::ToggleAndSwitch;
    autoAnalyseFromLibrary = autoAnalyse->isChecked();
}

void SettingsDialog::updateThresholdRange()
{
    updating = true;
    threshold->setRange(0, edited.algorithm == Algorithm::Ssim ? 50 : 15);
    threshold->setValue(edited.threshold());
    updating = false;
}

}
}
}
