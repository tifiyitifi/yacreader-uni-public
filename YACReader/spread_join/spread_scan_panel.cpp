#include "spread_scan_panel.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

SpreadScanPanel::SpreadScanPanel(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("spreadScanPanel"));
    setFocusPolicy(Qt::NoFocus);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 8, 12, 10);
    layout->setSpacing(6);

    progressLabel = new QLabel(this);
    progressLabel->setTextFormat(Qt::PlainText);
    progressLabel->setWordWrap(true);
    layout->addWidget(progressLabel);

    progressBar = new QProgressBar(this);
    progressBar->setRange(0, 100);
    progressBar->setValue(0);
    progressBar->setTextVisible(false);
    progressBar->setFixedHeight(5);
    layout->addWidget(progressBar);
    // A scan that never reports (a book with no candidate) must not leave an
    // empty bar under the title: the progress row is only there while it moves.
    progressLabel->hide();
    progressBar->hide();

    pairLabel = new QLabel(this);
    pairLabel->setObjectName(QStringLiteral("spreadPairStatus"));
    pairLabel->setTextFormat(Qt::PlainText);
    pairLabel->setWordWrap(true);
    layout->addWidget(pairLabel);

    // Both automatic joins are settings, not one-off corrections, and the panel
    // shows both whatever reading mode is on screen: the scan belongs to the
    // switch of the mode in use, so the other mode's switch must stay visible.
    // They stay usable when their join is off, so they are also the way back on.
    autoJoinCheckBox = new QCheckBox(tr("Join page manga spreads"), this);
    autoJoinCheckBox->setObjectName(QStringLiteral("spreadAutoJoinCheckBox"));
    autoJoinCheckBox->setChecked(true);
    autoJoinCheckBox->setToolTip(tr("Show the two halves of a spread as one picture, in single and double page mode"));
    connect(autoJoinCheckBox, &QCheckBox::toggled, this, [this](bool checked) { emit autoJoinPagedChanged(checked); });
    layout->addWidget(autoJoinCheckBox);

    autoJoinContinuousCheckBox = new QCheckBox(tr("Join spreads in continuous scroll"), this);
    autoJoinContinuousCheckBox->setObjectName(QStringLiteral("spreadAutoJoinContinuousCheckBox"));
    autoJoinContinuousCheckBox->setChecked(true);
    autoJoinContinuousCheckBox->setToolTip(tr("Show the two halves of a spread as one picture while scrolling"));
    connect(autoJoinContinuousCheckBox, &QCheckBox::toggled, this,
            [this](bool checked) { emit autoJoinContinuousChanged(checked); });
    layout->addWidget(autoJoinContinuousCheckBox);

    auto *sensitivityRow = new QHBoxLayout();
    auto *sensitivityLabel = new QLabel(tr("Sensitivity"), this);
    sensitivityRow->addWidget(sensitivityLabel);
    sensitivityCombo = new QComboBox(this);
    sensitivityCombo->setObjectName(QStringLiteral("spreadSensitivityCombo"));
    sensitivityCombo->addItem(tr("Strict"));
    sensitivityCombo->addItem(tr("Balanced"));
    sensitivityCombo->addItem(tr("Loose"));
    sensitivityCombo->setCurrentIndex(1);
    sensitivityCombo->setToolTip(tr("How eager the automatic joining is. Balanced is the default."));
    connect(sensitivityCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this,
            [this](int index) { emit sensitivityChanged(index); });
    sensitivityRow->addWidget(sensitivityCombo, 1);
    layout->addLayout(sensitivityRow);

    notSpreadButton = new QPushButton(tr("Not a spread"), this);
    notSpreadButton->setObjectName(QStringLiteral("spreadNotSpreadButton"));
    connect(notSpreadButton, &QPushButton::clicked, this, [this] { emit notSpreadRequested(); });
    layout->addWidget(notSpreadButton);

    // The manual join is directional: the reader says where the page on screen
    // goes, instead of the reader guessing the reading order for them.
    auto *joinLabel = new QLabel(tr("Manual join with the next page"), this);
    layout->addWidget(joinLabel);

    auto *joinRow = new QHBoxLayout();
    leftButton = new QPushButton(tr("This page on the left"), this);
    leftButton->setObjectName(QStringLiteral("spreadJoinLeftButton"));
    leftButton->setCheckable(true);
    leftButton->setToolTip(tr("Join the page on screen with the next one, this page on the left"));
    connect(leftButton, &QPushButton::clicked, this, [this] { emit joinSideRequested(true); });
    joinRow->addWidget(leftButton);

    rightButton = new QPushButton(tr("This page on the right"), this);
    rightButton->setObjectName(QStringLiteral("spreadJoinRightButton"));
    rightButton->setCheckable(true);
    rightButton->setToolTip(tr("Join the page on screen with the next one, this page on the right"));
    connect(rightButton, &QPushButton::clicked, this, [this] { emit joinSideRequested(false); });
    joinRow->addWidget(rightButton);
    layout->addLayout(joinRow);

    rescanButton = new QPushButton(tr("Measure again"), this);
    rescanButton->setObjectName(QStringLiteral("spreadRescanButton"));
    rescanButton->setToolTip(tr("Measure the spreads of this comic again; the manual verdicts are kept"));
    connect(rescanButton, &QPushButton::clicked, this, [this] { emit rescanRequested(); });
    layout->addWidget(rescanButton);

    clearButton = new QPushButton(tr("Clear marks"), this);
    clearButton->setObjectName(QStringLiteral("spreadClearButton"));
    clearButton->setToolTip(tr("Drop every manual verdict of this comic"));
    connect(clearButton, &QPushButton::clicked, this, [this] { emit clearRequested(); });
    layout->addWidget(clearButton);

    hide();
}

void SpreadScanPanel::setProgress(const QString &text, int percentValue)
{
    percent = qBound(0, percentValue, 100);
    progressLabel->setText(text);
    progressBar->setValue(percent);
    progressLabel->show();
    progressBar->show();
    emit progressChanged(percent);
}

void SpreadScanPanel::completeProgress()
{
    // The scan is over: the progress row folds away and the corrections stay.
    progressLabel->hide();
    progressBar->hide();
}

void SpreadScanPanel::setSensitivity(int level)
{
    const QSignalBlocker blocker(sensitivityCombo);
    // 3 is the retired "Custom" value of an older build: it behaved as Balanced.
    sensitivityCombo->setCurrentIndex(level == 3 ? 1 : qBound(0, level, 2));
}

int SpreadScanPanel::sensitivity() const
{
    return sensitivityCombo->currentIndex();
}

void SpreadScanPanel::setAutoJoinPaged(bool enabled)
{
    const QSignalBlocker blocker(autoJoinCheckBox);
    autoJoinCheckBox->setChecked(enabled);
}

void SpreadScanPanel::setAutoJoinContinuous(bool enabled)
{
    const QSignalBlocker blocker(autoJoinContinuousCheckBox);
    autoJoinContinuousCheckBox->setChecked(enabled);
}

void SpreadScanPanel::setAutoJoinSwitchesEnabled(bool enabled)
{
    autoJoinSwitchesEnabled = enabled;
    autoJoinCheckBox->setEnabled(enabled);
    autoJoinContinuousCheckBox->setEnabled(enabled);
}

void SpreadScanPanel::setPairStatus(const QString &text)
{
    pairLabel->setText(text);
}

void SpreadScanPanel::setActionsEnabled(bool enabled)
{
    notSpreadButton->setEnabled(enabled);
    leftButton->setEnabled(enabled);
    rightButton->setEnabled(enabled);
    // The automatic joins are settings, not corrections: turning a feature off
    // must not lock the switches that turn them back on. The cut mode does lock
    // them (setAutoJoinSwitchesEnabled), since joining is not available there.
    autoJoinCheckBox->setEnabled(autoJoinSwitchesEnabled);
    autoJoinContinuousCheckBox->setEnabled(autoJoinSwitchesEnabled);
    // Clear stays available when the corrections are not: it drops stale
    // verdicts after the option was turned off.
    clearButton->setEnabled(true);
}

void SpreadScanPanel::setPairSide(bool currentOnLeft, bool joined)
{
    const QSignalBlocker leftBlocker(leftButton);
    const QSignalBlocker rightBlocker(rightButton);
    leftButton->setChecked(joined && currentOnLeft);
    rightButton->setChecked(joined && !currentOnLeft);
}
