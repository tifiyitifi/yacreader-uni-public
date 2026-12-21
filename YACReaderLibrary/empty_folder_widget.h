#ifndef EMPTY_FOLDER_WIDGET_H
#define EMPTY_FOLDER_WIDGET_H

#include "empty_container_info.h"

class EmptyFolderWidget : public EmptyContainerInfo
{
    Q_OBJECT
public:
    explicit EmptyFolderWidget(QWidget *parent = nullptr);

    // The same widget says that a folder is empty and that every library is empty, because
    // the unified list is not a folder and should not name one.
    void setMessage(const QString &message);
    static QString folderMessage();

protected:
    void applyTheme(const Theme &theme) override;
};

#endif // EMPTY_FOLDER_WIDGET_H
