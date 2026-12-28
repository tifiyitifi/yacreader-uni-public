#ifndef __OVERLAP_SLIDER_H
#define __OVERLAP_SLIDER_H

#include <QSlider>
#include <QVector>

// spread-join: QSlider can only draw ticks at a fixed interval, and the values
// worth marking here are 12 (default), 20 (suggested ceiling) and 50 (hard
// limit), so the ticks are painted by hand right under the groove.
class OverlapSlider : public QSlider
{
public:
    explicit OverlapSlider(QWidget *parent = nullptr);

    void setTickValues(const QVector<int> &values);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QVector<int> tickValues;
};

#endif // __OVERLAP_SLIDER_H
