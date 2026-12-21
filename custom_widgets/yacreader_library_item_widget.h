#ifndef YACREADER_LIBRARY_ITEM_WIDGET_H
#define YACREADER_LIBRARY_ITEM_WIDGET_H

#include "themable.h"

#include <QIcon>
#include <QPixmap>
#include <QWidget>

class QLabel;
class QToolButton;
class QMouseEvent;
class QEvent;

class YACReaderLibraryItemWidget : public QWidget, protected Themable
{
    Q_OBJECT

public:
    YACReaderLibraryItemWidget(QString name, QString path, QWidget *parent = 0);
    QString name;
    QString path;

signals:
    void selected(QString, QString);
    void showOptions();

public slots:
    void showUpDownButtons(bool show);

    // bool eventFilter(QObject *object, QEvent *event);
    void select();
    void deselect();
    void setName(const QString &name);
    // an entry that is not a library has no options of its own
    void setPinned(bool pinned);
    // an entry that stands for the comics waiting in `trash`: it keeps the recycle bin
    // icon in both states, because it is not a library
    void setTrashIcon(bool value);

private:
    QIcon iconForState() const;
    QLabel *icon;
    QLabel *nameLabel;
    QLabel *optionsIconLabel;

    QToolButton *options;
    QToolButton *up;
    QToolButton *down;

    bool isSelected;
    bool pinned = false;
    bool usesTrashIcon = false;

protected:
    void applyTheme(const Theme &theme) override;
};

#endif // YACREADER_LIBRARY_ITEM_WIDGET_H
