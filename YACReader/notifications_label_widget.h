#ifndef NOTIFICATIONS_LABEL_WIDGET_H
#define NOTIFICATIONS_LABEL_WIDGET_H

#include <QWidget>

class QLabel;
class QPropertyAnimation;
class QGraphicsOpacityEffect;
class QTimer;

class NotificationsLabelWidget : public QWidget
{
    Q_OBJECT
private:
    QLabel *textLabel;
    QPropertyAnimation *anim;
    QGraphicsOpacityEffect *effect;
    QTimer *fadeTimer = nullptr;

protected:
    void paintEvent(QPaintEvent *) override;

public:
    NotificationsLabelWidget(QWidget *parent);

public slots:
    // Shows the text for the default time (half a second), then fades it out.
    void flash();
    // Same, but the text stays readable for `msecs`: a result the reader has to
    // read (a saved file name, an error) must not disappear before it is read.
    void flashFor(int msecs);
    // Keeps the notification on screen while a long job reports its progress.
    // The next flash() or fade() starts the fade again.
    void setPersistent(bool persistent);
    // Starts the fade out; used when a persistent notification is no longer needed.
    void fade();
    void setText(const QString &text);
    void updatePosition();
};

#endif
