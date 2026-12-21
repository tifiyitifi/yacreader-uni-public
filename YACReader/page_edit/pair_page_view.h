#ifndef YACREADER_PAGE_EDIT_PAIR_PAGE_VIEW_H
#define YACREADER_PAGE_EDIT_PAIR_PAGE_VIEW_H

#include "themable.h"

#include <QImage>
#include <QString>
#include <QWidget>

namespace YACReader {
namespace PageEdit {

// One full page of the comparison, or the placeholder that stands for the pages
// the other file does not have there.
//
// It paints what it is given and nothing else: the window decides which page or
// which placeholder to show, and this widget fits it into the column. A page is
// never enlarged past its own size, so a low-resolution page does not turn into a
// blurry wall, and the two columns stay comparable.
class PairPageView : public QWidget, protected Themable
{
    Q_OBJECT
public:
    explicit PairPageView(QWidget *parent = nullptr);

    void setPage(const QImage &image);
    // A run of pages the other file does not have, in 1-based page numbers. The
    // title says how many, the detail says which.
    void setMissing(int count, int first, int last);
    void setExtra(int count, int first, int last);
    void setFailure(const QString &text);
    void setEmpty(const QString &text);

    bool hasPage() const { return !image.isNull(); }
    // The sentence the placeholder shows, empty when a page is on screen.
    QString titleText() const { return title; }

protected:
    void paintEvent(QPaintEvent *event) override;
    void applyTheme(const Theme &theme) override;

private:
    enum class Mode {
        Empty,
        Page,
        Missing,
        Extra,
        Failure,
    };

    QRect fittedRect() const;

    Mode mode = Mode::Empty;
    QImage image;
    QString title;
    QString detail;
    QColor pageBackground;
    QColor pageText;
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_PAIR_PAGE_VIEW_H
