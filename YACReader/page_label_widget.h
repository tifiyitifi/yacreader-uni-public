#ifndef PAGE_LABEL_WIDGET_H
#define PAGE_LABEL_WIDGET_H

#include "themable.h"

#include <QWidget>

class QLabel;
class QPropertyAnimation;

// The page/time label of the reader, shown over the top corner of the page. It normally sits
// on the right; the left pane of a comparison moves it to the left corner so the two panes
// do not both pile their information against the middle of the window.
class PageLabelWidget : public QWidget, protected Themable
{
    Q_OBJECT
public:
    enum class Anchor {
        Right,
        Left
    };

    PageLabelWidget(QWidget *parent);

    void setAnchor(Anchor anchor);
    Anchor anchor() const;

protected:
    void paintEvent(QPaintEvent *) override;
    void applyTheme(const Theme &theme) override;

public slots:
    void show();
    void hide();
    void setText(const QString &text);
    // The second line: the name of the page's file. Empty hides it, so the
    // label keeps its one-line height for a source that names no page (a PDF).
    void setFileText(const QString &text);
    void updatePosition();

private:
    int anchorX(const QWidget *parent) const;
    void updateFileText();

    QLabel *textLabel;
    QLabel *fileLabel;
    QString fileText;
    QPropertyAnimation *animation;
    QColor infoBackgroundColor;
    int fontSizePx = 0;
    Anchor labelAnchor = Anchor::Right;
};

#endif
