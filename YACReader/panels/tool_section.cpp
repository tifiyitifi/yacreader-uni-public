#include "tool_section.h"

#include "floating_panel.h"
#include "panel_layout_store.h"
#include "wheel_guard.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QToolButton>
#include <QVBoxLayout>

namespace YACReader {
namespace Panels {

namespace {

constexpr int kHeaderHeight = 24;

} // namespace

ToolSection::ToolSection(const QString &id, QWidget *parent)
    : QWidget(parent), sectionId(id)
{
    setObjectName(QStringLiteral("toolSection"));
    layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    headerWidget = new QWidget(this);
    headerWidget->setObjectName(QStringLiteral("toolSectionHeader"));
    headerWidget->setFixedHeight(kHeaderHeight);
    auto *headerRow = new QHBoxLayout(headerWidget);
    headerRow->setContentsMargins(10, 0, 4, 0);
    headerRow->setSpacing(4);

    handle = new PanelDragHandle(headerWidget);
    handle->setObjectName(QStringLiteral("toolSectionTitleArea"));
    handle->setMinimumWidth(24);
    titleLabel = new QLabel(handle);
    titleLabel->setObjectName(QStringLiteral("toolSectionTitle"));
    handle->contentLayout()->addWidget(titleLabel);
    statusLabel = new QLabel(handle);
    statusLabel->setObjectName(QStringLiteral("toolSectionStatus"));
    statusLabel->hide();
    handle->contentLayout()->addWidget(statusLabel);
    handle->contentLayout()->addStretch(1);
    headerRow->addWidget(handle, 1);

    collapse = new QToolButton(headerWidget);
    collapse->setObjectName(QStringLiteral("toolSectionCollapse"));
    collapse->setAutoRaise(true);
    collapse->setFocusPolicy(Qt::NoFocus);
    collapse->setCheckable(true);
    collapse->setFixedSize(20, 20);
    headerRow->addWidget(collapse);

    close = new QToolButton(headerWidget);
    close->setObjectName(QStringLiteral("toolSectionClose"));
    close->setAutoRaise(true);
    close->setFocusPolicy(Qt::NoFocus);
    close->setFixedSize(20, 20);
    close->setText(QStringLiteral("\u00d7"));
    close->setToolTip(tr("Close this block"));
    close->hide();
    headerRow->addWidget(close);

    layout->addWidget(headerWidget);

    connect(collapse, &QToolButton::clicked, this, [this] { setCollapsed(!collapsed); });
    connect(close, &QToolButton::clicked, this, [this] { emit closeRequested(); });

    body = new QWidget(this);
    body->setObjectName(QStringLiteral("toolSectionBody"));
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(10, 4, 10, 10);
    bodyLayout->setSpacing(6);
    layout->addWidget(body);

    // A section remembers its own fold: the window it lives in may change and a
    // detached block may come back, and neither should open it again.
    collapsed = PanelLayoutStore::shared().sectionCollapsed(sectionId);
    updateCollapseButton();
    body->setVisible(!collapsed);
}

ToolSection::~ToolSection() = default;

QString ToolSection::id() const
{
    return sectionId;
}

void ToolSection::setTitle(const QString &title)
{
    titleLabel->setText(title);
}

QString ToolSection::title() const
{
    return titleLabel->text();
}

void ToolSection::setContent(QWidget *content)
{
    auto *bodyLayout = qobject_cast<QVBoxLayout *>(body->layout());
    if (bodyLayout == nullptr) {
        return;
    }
    // The section owns what it shows; the old content goes with it.
    while (QLayoutItem *item = bodyLayout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->deleteLater();
        }
        delete item;
    }
    if (content != nullptr) {
        content->setParent(body);
        bodyLayout->addWidget(content);
        auto *wheelGuard = new WheelGuard(content);
        wheelGuard->watch(content);
    }
    body->setVisible(!collapsed);
}

QWidget *ToolSection::content() const
{
    auto *bodyLayout = qobject_cast<QVBoxLayout *>(body->layout());
    if (bodyLayout == nullptr || bodyLayout->count() == 0) {
        return nullptr;
    }
    return bodyLayout->itemAt(0)->widget();
}

void ToolSection::setStatusText(const QString &text)
{
    statusLabel->setText(text);
    statusLabel->setVisible(!text.isEmpty());
}

QString ToolSection::statusText() const
{
    return statusLabel->text();
}

void ToolSection::setCollapsible(bool value)
{
    collapsible = value;
    collapse->setVisible(collapsible);
    if (!collapsible) {
        setCollapsed(false);
    }
}

bool ToolSection::isCollapsible() const
{
    return collapsible;
}

void ToolSection::setClosable(bool value)
{
    closable = value;
    close->setVisible(closable);
}

bool ToolSection::isClosable() const
{
    return closable;
}

bool ToolSection::isCollapsed() const
{
    return collapsed;
}

void ToolSection::setCollapsed(bool value)
{
    if (!collapsible) {
        value = false;
    }
    if (collapsed == value) {
        return;
    }
    collapsed = value;
    body->setVisible(!collapsed);
    updateCollapseButton();
    PanelLayoutStore::shared().setSectionCollapsed(sectionId, collapsed);
    updateGeometry();
    emit collapsedChanged(collapsed);
}

void ToolSection::toggleCollapsed()
{
    setCollapsed(!collapsed);
}

QWidget *ToolSection::header() const
{
    return headerWidget;
}

PanelDragHandle *ToolSection::dragHandle() const
{
    return handle;
}

QToolButton *ToolSection::collapseButton() const
{
    return collapse;
}

QToolButton *ToolSection::closeButton() const
{
    return close;
}

QSize ToolSection::sizeHint() const
{
    return layout->sizeHint();
}

QSize ToolSection::minimumSizeHint() const
{
    return layout->minimumSize();
}

void ToolSection::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(QColor(255, 255, 255, 28), 1));
    painter.drawLine(0, 0, width(), 0);
}

void ToolSection::updateCollapseButton()
{
    collapse->setArrowType(collapsed ? Qt::RightArrow : Qt::DownArrow);
    collapse->setChecked(collapsed);
    collapse->setToolTip(collapsed ? tr("Show this block") : tr("Fold this block to its title"));
    titleLabel->setProperty("collapsed", collapsed);
}

} // namespace Panels
} // namespace YACReader
