#include "wheel_guard.h"

#include <QAbstractItemView>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QWidget>

namespace {

bool isWheelValueControl(QWidget *widget)
{
    if (qobject_cast<QScrollBar *>(widget) != nullptr) {
        return false;
    }
    return qobject_cast<QAbstractSpinBox *>(widget) != nullptr || qobject_cast<QComboBox *>(widget) != nullptr ||
            qobject_cast<QAbstractSlider *>(widget) != nullptr;
}

QWidget *owningValueControl(QWidget *widget)
{
    for (QWidget *current = widget; current != nullptr; current = current->parentWidget()) {
        if (isWheelValueControl(current)) {
            return current;
        }
    }
    return nullptr;
}

QScrollArea *nearestScrollArea(QWidget *widget)
{
    for (QWidget *current = widget->parentWidget(); current != nullptr; current = current->parentWidget()) {
        if (auto *scrollArea = qobject_cast<QScrollArea *>(current)) {
            return scrollArea;
        }
    }
    return nullptr;
}

bool focusIsInside(QWidget *control)
{
    QWidget *focus = QApplication::focusWidget();
    return focus != nullptr && (focus == control || control->isAncestorOf(focus));
}

} // namespace

WheelGuard::WheelGuard(QObject *parent)
    : QObject(parent)
{
}

void WheelGuard::watch(QWidget *root)
{
    if (root == nullptr) {
        return;
    }
    const auto attach = [this](QWidget *control) {
        if (control->focusPolicy() == Qt::WheelFocus) {
            control->setFocusPolicy(Qt::StrongFocus);
        }
        install(control);
        installChildren(control);
    };

    if (isWheelValueControl(root)) {
        attach(root);
    }
    const auto controls = root->findChildren<QWidget *>();
    for (QWidget *control : controls) {
        if (isWheelValueControl(control)) {
            attach(control);
        }
    }
}

void WheelGuard::install(QWidget *widget)
{
    if (guarded.contains(widget)) {
        return;
    }
    guarded.insert(widget);
    widget->installEventFilter(this);
    connect(widget, &QObject::destroyed, this, [this, widget] { guarded.remove(widget); });
}

void WheelGuard::installChildren(QWidget *widget)
{
    // A combo box's popup is a window child: the list inside it keeps the
    // wheel so an open popup can still be scrolled.
    const auto children = widget->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
    for (QWidget *child : children) {
        if (child->isWindow() || qobject_cast<QAbstractItemView *>(child) != nullptr) {
            continue;
        }
        install(child);
        installChildren(child);
    }
}

bool WheelGuard::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() != QEvent::Wheel) {
        return false;
    }
    auto *widget = qobject_cast<QWidget *>(watched);
    if (widget == nullptr) {
        return false;
    }
    QWidget *control = owningValueControl(widget);
    if (control == nullptr || focusIsInside(control)) {
        return false;
    }
    if (QScrollArea *scrollArea = nearestScrollArea(control)) {
        QCoreApplication::sendEvent(scrollArea->viewport(), event);
    }
    return true;
}
