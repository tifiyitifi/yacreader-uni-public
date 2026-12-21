#ifndef GOTO_FLOW_TOOLBAR_H
#define GOTO_FLOW_TOOLBAR_H

#include "themable.h"

#include <QStackedWidget>
#include <QWidget>

class QLineEdit;
class QIntValidator;
class QPushButton;
class QSlider;
class QLabel;

class GoToFlowToolBar : public QStackedWidget, protected Themable
{
    Q_OBJECT
protected:
    void applyTheme(const Theme &theme) override;

private:
    QLineEdit *edit;
    QSlider *slider;
    QIntValidator *v;
    QPushButton *centerButton;
    QPushButton *goToButton;
    QPushButton *goToButton2;
    QLabel *pageHint;
    QLabel *virtualLabel;
    QWidget *bar;
    void paintEvent(QPaintEvent *) override;

public:
    GoToFlowToolBar(QWidget *parent = nullptr);

    // The number of slides and the slide the flow is on, 0-based. The page flow
    // is one slide per file page, so these are file pages.
    int pageCount() const;
    int page() const;

public slots:
    void setPage(int pageNumber);
    void setTop(int numPages);
    // The processed page the file page belongs to: the toolbar names the flow as
    // file pages and shows the sliced page next to it, so the two numbers the
    // reader sees (this bar and the page label) do not disagree.
    void setVirtualPage(int current, int total, bool visible);
    void goTo();
    void centerSlide();
    void updateOptions();
signals:
    void setCenter(unsigned int);
    void goToPage(unsigned int);
};

#endif
