#ifndef __GOTO_FLOW_WIDGET_H
#define __GOTO_FLOW_WIDGET_H

#include "themable.h"
#include "yacreader_global_gui.h"
#include "yacreader_page_flow_rhi.h"

#include <QQueue>
#include <QSet>
#include <QSettings>
#include <QVector>
#include <QWidget>

using namespace YACReader;

class QSettings;
class GoToFlowToolBar;
class QVBoxLayout;
class QKeyEvent;
class QEvent;
class QHideEvent;
class QListWidget;
class QShowEvent;

class GoToFlowWidget : public QWidget, protected Themable
{
    Q_OBJECT

public:
    GoToFlowWidget(QWidget *parent = nullptr, FlowType flowType = CoverFlowLike);
    ~GoToFlowWidget() override;

    // The flow is one slide per file page. `currentSlide` is 0-based.
    int slideCount() const;
    int currentSlide() const;
    bool usesNativeRhiWindow() const { return rhiFlow != nullptr; }
    QString renderingSystemInfo() const;

public slots:
    void reset();
    void centerSlide(int slide);
    void setPageNumber(int page);
    void setFlowType(FlowType flowType);
    void setNumSlides(unsigned int slides);
    void setImageReady(int index, const QByteArray &image);
    void updateSize();
    void updateConfig(QSettings *settings);
    void setFlowRightToLeft(bool b);
    // A sliced comic: the flow keeps one slide per file page, and the bar adds
    // the sliced page the file page belongs to. `visible` false is the normal
    // reader, where the bar names a plain page.
    void setVirtualPage(int current, int total, bool visible);
    // page-edit: pages a filter keeps. The flow still shows the file pages, but
    // its selection and its arrow/wheel steps skip the dropped ones. An empty
    // vector turns the filter off.
    //
    // The cut preview does not use it: its page flow stays whole and only the
    // reader's previous/next skip the hidden pages. The API is kept because the
    // flow owns a filtered walk and it may come back for another filter.
    void setPageFilter(const QVector<bool> &visible);
    // True while a filter is set. The cut preview leaves it clear, so the page
    // flow shows every page of the book.
    bool hasPageFilter() const { return !pageFilter.isEmpty(); }

signals:
    void goToPage(unsigned int);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void applyTheme(const Theme &theme) override;

private:
    void updateSoftwareFlowMetrics();
    void updateSoftwareFlowEdgeSpacing();
    void updateSoftwareThumbnail(int index);
    void updateSoftwareThumbnailWindow();
    void enqueueSoftwareThumbnail(int index);
    void processNextSoftwareThumbnail();
    void clearSoftwareThumbnailQueue();
    // page-edit: the nearest kept page at or after `page` (direction >= 0) or at
    // or before it, -1 when none is kept.
    int snapPage(int page, int direction) const;

    QVBoxLayout *mainLayout;
    GoToFlowToolBar *toolBar;
    YACReaderPageFlow3D *rhiFlow = nullptr;
    QWidget *rhiContainer = nullptr;
    QListWidget *softwareFlow = nullptr;
    QVector<QByteArray> softwareImages;
    QSize imageSize;
    bool softwareRendering = false;
    bool rightToLeft = false;
    int softwareCurrentPage = -1;
    int wheelDeltaAccumulator = 0;
    int softwareThumbnailFirst = -1;
    int softwareThumbnailLast = -1;
    bool softwareThumbnailDecodeScheduled = false;
    QQueue<int> softwareThumbnailQueue;
    QSet<int> softwareQueuedThumbnails;
    QSet<int> softwareDecodedThumbnails;
    QVector<bool> pageFilter;
};

#endif
