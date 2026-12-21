#ifndef WEBTOON_BACKGROUND_DIALOG_H
#define WEBTOON_BACKGROUND_DIALOG_H

#include "webtoon_background.h"

#include <QDialog>
#include <QVector>

class QCheckBox;
class QLabel;
class QVBoxLayout;

// webtoon: the window that lists the colours of the empty bands of the book.
// Every band is compressed by default; unticking a colour keeps the bands of
// that colour on the page (they still end a drawing, they are just not dropped).
// It is not modal: closing it only hides it, and the same window comes back from
// the reader's menu, with the candidates and the ticks it had.
//
// The page numbers are file pages (1-based), the strongest first; clicking one
// asks the reader to show it, so a candidate can be judged on the page it came
// from instead of on a colour square.
class WebtoonBackgroundDialog : public QDialog
{
    Q_OBJECT
public:
    explicit WebtoonBackgroundDialog(QWidget *parent = nullptr);

    // Rebuilds the rows. The candidates are listed strongest first; every row is
    // ticked unless its colour is in `kept`.
    void setCandidates(const QVector<Webtoon::BackgroundCandidate> &candidates,
                       const QVector<Webtoon::BackgroundColor> &kept);

signals:
    // The reader pressed "Use these colours": the colours that stay unticked are
    // the bands that are no longer compressed.
    void applied(const QVector<Webtoon::BackgroundColor> &kept);
    // The reader clicked a page number: show that file page.
    void pageRequested(int sourcePage);

private:
    void applyChoices();

    QVBoxLayout *rows = nullptr;
    QLabel *summary = nullptr;
    QVector<QCheckBox *> checkBoxes;
    QVector<Webtoon::BackgroundColor> colors;
};

#endif // WEBTOON_BACKGROUND_DIALOG_H
