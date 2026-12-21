#ifndef COMIC_PAGE_LABEL_H
#define COMIC_PAGE_LABEL_H

#include "page_edit/cut_colors.h"
#include "page_edit/page_edit_plan.h"

#include <QLabel>
#include <QList>
#include <QPointF>
#include <QRectF>

class QPainter;

class ComicPageLabel : public QLabel, protected YACReader::PageEdit::CutColorable
{
    Q_OBJECT

public:
    explicit ComicPageLabel(QWidget *parent = nullptr);
    void setBookFoldShadow(bool enabled, qreal seamRatio, Qt::Orientation seamOrientation);
    // page-edit: what this label draws over each page it shows, left to right.
    // One entry for a single page, two for a double page; an empty list draws
    // nothing. The viewer only passes marks while cut mode is on, so a page that
    // will not be written to the copy looks that way exactly where the marks are
    // being edited.
    void setPageStates(const QList<YACReader::PageEdit::PageOverlayState> &states);
    const QList<YACReader::PageEdit::PageOverlayState> &pageStates() const { return states; }
    // The two mark colours the page draws with, as the settings hold them.
    const YACReader::PageEdit::CutColors &cutColors() const { return colors; }

protected:
    void paintEvent(QPaintEvent *event) override;
    void applyCutColors(const YACReader::PageEdit::CutColors &colors) override;

private:
    void drawPageStates(QPainter &painter) const;
    QRectF pageArea() const;
    QRectF pageAreaForSide(int side) const;

    bool foldShadowEnabled = false;
    qreal foldSeamRatio = 0.5;
    Qt::Orientation foldSeamOrientation = Qt::Vertical;
    QList<YACReader::PageEdit::PageOverlayState> states;
    YACReader::PageEdit::CutColors colors;
};

#endif
