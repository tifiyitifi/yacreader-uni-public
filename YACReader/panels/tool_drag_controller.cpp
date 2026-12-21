#include "tool_drag_controller.h"

#include "floating_panel.h"
#include "tool_panel.h"
#include "tool_section.h"

#include <QApplication>
#include <QKeyEvent>

namespace YACReader {
namespace Panels {

namespace {

constexpr int kDragThreshold = 6;

} // namespace

ToolDragController::ToolDragController(ToolPanel *panel, QObject *parent)
    : QObject(parent), host(panel)
{
}

void ToolDragController::setPanel(ToolPanel *panel)
{
    host = panel;
}

ToolPanel *ToolDragController::panel() const
{
    return host;
}

void ToolDragController::watch(ToolSection *section)
{
    if (section == nullptr) {
        return;
    }
    PanelDragHandle *handle = section->dragHandle();
    if (handle == nullptr) {
        return;
    }
    handle->setSteps([this, section](const QPoint &global) { press(section, global); },
                     [this](const QPoint &global) { move(global); },
                     [this](const QPoint &global) { release(global); },
                     [section] {
                         if (section->isCollapsible()) {
                             section->toggleCollapsed();
                         }
                     });
}

void ToolDragController::unwatch(ToolSection *section)
{
    if (section == nullptr) {
        return;
    }
    if (PanelDragHandle *handle = section->dragHandle()) {
        handle->setSteps(nullptr, nullptr, nullptr, nullptr);
    }
}

void ToolDragController::press(ToolSection *section, const QPoint &globalPosition)
{
    if (host == nullptr || section == nullptr) {
        return;
    }
    this->section = section;
    pressGlobal = globalPosition;
    pressed = true;
    dragging = false;
    if (!listening) {
        qApp->installEventFilter(this);
        listening = true;
    }
}

void ToolDragController::move(const QPoint &globalPosition)
{
    if (!pressed || section == nullptr || host == nullptr) {
        return;
    }
    if (!dragging && (globalPosition - pressGlobal).manhattanLength() < kDragThreshold) {
        return;
    }
    if (!dragging) {
        dragging = true;
        host->beginSectionDrag(section);
    }
    host->updateSectionDragAt(globalPosition);
}

void ToolDragController::release(const QPoint &globalPosition)
{
    if (dragging && host != nullptr) {
        host->updateSectionDragAt(globalPosition);
        host->finishSectionDrag();
    }
    reset();
}

void ToolDragController::cancel()
{
    if (dragging && host != nullptr) {
        host->cancelSectionDrag();
    }
    reset();
}

bool ToolDragController::isPressed() const
{
    return pressed;
}

bool ToolDragController::isDragging() const
{
    return dragging;
}

ToolSection *ToolDragController::pressedSection() const
{
    return section;
}

bool ToolDragController::eventFilter(QObject *watched, QEvent *event)
{
    if (pressed && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape) {
            cancel();
            return true;
        }
    }
    return QObject::eventFilter(watched, event);
}

void ToolDragController::reset()
{
    if (listening) {
        qApp->removeEventFilter(this);
        listening = false;
    }
    section = nullptr;
    pressed = false;
    dragging = false;
}

} // namespace Panels
} // namespace YACReader
