#ifndef YACREADER_WHEEL_GUARD_H
#define YACREADER_WHEEL_GUARD_H

#include <QObject>
#include <QSet>

class QWidget;

// Keeps the mouse wheel from changing a value control under the pointer while
// the reader is only scrolling. A spin box, combo box or slider consumes the
// wheel even when it has no keyboard focus (and QComboBox does so by default in
// the common style), so an Options page or a scrolling section used to change a
// field while being scrolled. An unfocused value control forwards the wheel to
// its nearest QScrollArea viewport, or swallows it when there is none; a
// focused control keeps the wheel and changes normally.
//
// watch() must be called after the root's controls exist. The guard is meant
// to live with the root (parented to it) so its event filters go away with it.
// Combo box popups are skipped: their list must keep the wheel while open.
class WheelGuard : public QObject
{
public:
    explicit WheelGuard(QObject *parent = nullptr);

    void watch(QWidget *root);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void install(QWidget *widget);
    void installChildren(QWidget *widget);

    QSet<QObject *> guarded;
};

#endif // YACREADER_WHEEL_GUARD_H
