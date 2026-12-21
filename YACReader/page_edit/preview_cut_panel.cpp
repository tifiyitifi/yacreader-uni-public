#include "preview_cut_panel.h"

#include "yacreader_global.h"

#include <QFont>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace YACReader {
namespace PageEdit {
namespace {
constexpr int kExpandedWidth = 286;
constexpr int kPanelHeight = 218;
} // namespace

PreviewCutPanel::PreviewCutPanel(QWidget *parent)
    : FloatingPanel(parent)
{
    setObjectName(QStringLiteral("previewCutPanel"));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setFixedSize(kExpandedWidth, kPanelHeight);
    setToolTip(tr("Preview cut: drag the panel to move it, and choose which pages to show"));

    // A window of its own, but placed and remembered like every floating panel:
    // a share of the page area, no fade (the sheet is always opaque so it can be
    // clicked without hovering it first), no grip (the panel's size is the rule
    // list's own).
    setLayoutId(QStringLiteral("cutPreview"));
    setAnchor(Anchor::Fraction);
    setDefaultCorner(YACReader::Panels::PanelCorner::TopRight);
    setResizable(false);
    setFadeEnabled(false);

    content = new QWidget(this);
    content->setObjectName(QStringLiteral("previewCutContent"));
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(12, 10, 12, 12);
    layout->setSpacing(6);

    titleLabel = new QLabel(tr("Preview cut"), content);
    QFont titleFont = titleLabel->font();
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);
    layout->addWidget(titleLabel);

    keyLabel = new QLabel(content);
    keyLabel->setWordWrap(true);
    QFont keyFont = keyLabel->font();
    keyFont.setPixelSize(11);
    keyLabel->setFont(keyFont);
    layout->addWidget(keyLabel);

    countsLabel = new QLabel(content);
    countsLabel->setWordWrap(true);
    layout->addWidget(countsLabel);

    keepRangesButton = new QRadioButton(tr("Keep the in/out ranges only"), content);
    combinedButton = new QRadioButton(tr("Ranges minus the removal marks"), content);
    removeOnlyButton = new QRadioButton(tr("Remove the marked pages only"), content);
    layout->addWidget(keepRangesButton);
    layout->addWidget(combinedButton);
    layout->addWidget(removeOnlyButton);

    saveButton = new QPushButton(tr("Save as..."), content);
    layout->addWidget(saveButton);
    auto *disableButton = new QPushButton(tr("Turn preview off"), content);
    layout->addWidget(disableButton);
    layout->addStretch(1);

    content->setGeometry(0, 0, kExpandedWidth, kPanelHeight);

    connect(keepRangesButton, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked) {
            rule = CutRule::KeepRanges;
            emit ruleChanged(rule);
        }
    });
    connect(combinedButton, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked) {
            rule = CutRule::KeepRangesMinusRemoved;
            emit ruleChanged(rule);
        }
    });
    connect(removeOnlyButton, &QRadioButton::toggled, this, [this](bool checked) {
        if (checked) {
            rule = CutRule::RemoveOnly;
            emit ruleChanged(rule);
        }
    });
    connect(saveButton, &QPushButton::clicked, this, [this] { emit saveRequested(rule); });
    connect(disableButton, &QPushButton::clicked, this, &PreviewCutPanel::disableRequested);

    setRule(rule);
    initTheme(this);
}

void PreviewCutPanel::applyTheme(const Theme &theme)
{
    backdrop = theme.goToFlowWidget.flowBackgroundColor;
    foreground = theme.goToFlowWidget.flowTextColor;

    // The content sits on the translucent sheet, so it cannot follow the application
    // palette: a light theme would draw dark text on a dark sheet, or the other way
    // round. The sheet is the background of the theme and the text is its foreground.
    const bool darkSheet = backdrop.lightness() < foreground.lightness();
    const QColor buttonBackground = darkSheet ? backdrop.lighter(150) : backdrop.darker(110);
    QColor buttonBorder = foreground;
    buttonBorder.setAlphaF(0.35);

    content->setStyleSheet(QStringLiteral(
                                   "QLabel { color: %1; }"
                                   "QRadioButton { color: %1; }"
                                   "QPushButton { color: %1; background: %2; border: 1px solid %3; padding: 4px; }")
                                   .arg(foreground.name(), buttonBackground.name(), buttonBorder.name()));
    update();
}

void PreviewCutPanel::setRule(CutRule newRule)
{
    rule = newRule;
    const QSignalBlocker keepBlocker(keepRangesButton);
    const QSignalBlocker combinedBlocker(combinedButton);
    const QSignalBlocker removeBlocker(removeOnlyButton);
    keepRangesButton->setChecked(rule == CutRule::KeepRanges);
    combinedButton->setChecked(rule == CutRule::KeepRangesMinusRemoved);
    removeOnlyButton->setChecked(rule == CutRule::RemoveOnly);
}

void PreviewCutPanel::setCounts(int kept, int total)
{
    countsLabel->setText(tr("Showing %1 of %2 pages").arg(kept).arg(total));
}

void PreviewCutPanel::setKeyText(const QString &key)
{
    keyLabel->setText(tr("Drag the panel to move it. %1 turns the preview off.").arg(key));
}

void PreviewCutPanel::showEvent(QShowEvent *event)
{
    restorePlaceOnce();
    YACReader::Panels::FloatingPanel::showEvent(event);
    // A sheet over the page: it must not be hidden under the view's own labels.
    raise();
}

QPoint PreviewCutPanel::defaultPosition() const
{
    QWidget *area = parentWidget();
    if (area == nullptr) {
        return pos();
    }
    // The old panel sat at the right edge, centred vertically; a 218 px list at
    // the default 9% corner would sit too close to the toolbar to read.
    return QPoint(qMax(0, area->width() - width() - 8), qMax(0, (area->height() - height()) / 2));
}

void PreviewCutPanel::restorePlaceOnce()
{
    if (placeRestored) {
        // The store is the truth on every opening: a place the reader left in
        // this book comes back in the next one, even though the window lives on.
        restorePosition();
        return;
    }
    placeRestored = true;
    if (!adoptLegacyPosition()) {
        restorePosition();
    }
}

bool PreviewCutPanel::adoptLegacyPosition()
{
    QWidget *area = parentWidget();
    if (area == nullptr || area->width() <= 0 || area->height() <= 0) {
        return false;
    }

    QSettings settings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    if (settings.value(QStringLiteral("previewCutPanelPlaceMigrated"), false).toBool()) {
        return false;
    }
    settings.setValue(QStringLiteral("previewCutPanelPlaceMigrated"), true);
    if (!settings.contains(QStringLiteral("previewCutPanelX")) ||
        !settings.contains(QStringLiteral("previewCutPanelY"))) {
        return false;
    }
    const qreal centreX = settings.value(QStringLiteral("previewCutPanelX")).toDouble();
    const qreal centreY = settings.value(QStringLiteral("previewCutPanelY")).toDouble();
    if (centreX < 0.0 || centreY < 0.0) {
        return false;
    }

    // The old pair was the panel's centre; the shared store writes its top-left.
    const qreal left = qBound(0.0, (centreX * area->width() - width() / 2.0) / area->width(), 1.0);
    const qreal top = qBound(0.0, (centreY * area->height() - height() / 2.0) / area->height(), 1.0);
    applyPositionFraction(QPointF(left, top));
    storePosition();
    return true;
}

void PreviewCutPanel::wheelEvent(QWheelEvent *event)
{
    // Ignoring it hands the wheel back to the viewport, which scrolls the page.
    event->ignore();
}

void PreviewCutPanel::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // Opaque on purpose: the reader must be able to read the rules and click
    // them with the mouse anywhere else on the page, not only while hovering.
    QColor sheetColor = backdrop;
    sheetColor.setAlpha(255);
    painter.setPen(Qt::NoPen);
    painter.setBrush(sheetColor);
    painter.drawRoundedRect(rect(), 8, 8);
}

} // namespace PageEdit
} // namespace YACReader
