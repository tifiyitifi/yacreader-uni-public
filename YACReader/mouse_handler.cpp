#include "mouse_handler.h"

#include "configuration.h"
#include "goto_flow_widget.h"
#include "magnifying_glass.h"
#include "render.h"
#include "viewer.h"

#include <QScrollBar>

using namespace YACReader;

YACReader::MouseHandler::MouseHandler(Viewer *viewer)
    : viewer(viewer)
{
}

void YACReader::MouseHandler::mousePressEvent(QMouseEvent *event)
{
    if (viewer->ocrMode) {
        if (event->button() == Qt::LeftButton) {
            viewer->ocrBeginSelection(event->position().toPoint());
            event->accept();
        }
        return;
    }

    if (event->button() == Qt::LeftButton) {
        viewer->drag = true;
        auto position = event->position();
        dragOrigin = dragLatestPosition = position;
        viewer->setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
}

void YACReader::MouseHandler::mouseReleaseEvent(QMouseEvent *event)
{
    // The page can be turned while capture mode is on: the capture rectangle owns
    // the left button, and the side buttons are page turns, not clicks on the page.
    if (event->button() == Qt::ForwardButton) {
        viewer->right();
        event->accept();
        return;
    }

    if (event->button() == Qt::BackButton) {
        viewer->left();
        event->accept();
        return;
    }

    if (viewer->ocrMode) {
        if (event->button() == Qt::LeftButton && viewer->ocrSelecting) {
            viewer->ocrFinishSelection(event->position().toPoint());
            event->accept();
        }
        return;
    }

    auto wasDragging = viewer->drag;

    if (event->button() == Qt::LeftButton) {
        viewer->drag = false;
        viewer->setCursor(Qt::OpenHandCursor);
        event->accept();
    }

    auto position = event->position();
    auto dragDistance = QLineF(position, dragOrigin).length();

    auto mouseMode = Configuration::getConfiguration().getMouseMode();
    switch (mouseMode) {
    case Normal:
        return;
    case LeftRightNavigation:
        if (wasDragging && (dragDistance > 25)) {
            return;
        }

        if (event->button() == Qt::LeftButton) {
            viewer->left();
            event->accept();
            return;
        }

        if (event->button() == Qt::RightButton) {
            viewer->right();
            event->accept();
            return;
        }

        break;
    case HotAreas:
        if (wasDragging && (dragDistance > 25)) {
            return;
        }

        if (event->button() == Qt::LeftButton) {
            if (position.x() < viewer->width() / 2) {
                viewer->left();
            } else {
                viewer->right();
            }
        }

        break;
    };
}

void YACReader::MouseHandler::mouseMoveEvent(QMouseEvent *event)
{
    if (viewer->ocrMode) {
        const QPoint position = event->position().toPoint();
        if (viewer->ocrSelecting) {
            viewer->ocrUpdateSelection(position);
            event->accept();
        } else {
            viewer->setCursor(viewer->ocrCursorAt(position));
        }
        return;
    }

    viewer->showCursor();
    viewer->hideCursorTimer->start(2500);

    auto position = event->position();

    if (viewer->magnifyingGlassShown)
        // Route through moveMagnifyingGlassTo so the loupe uses the same eased content center
        // and on-screen-clamped widget position as its own mouseMoveEvent handler, instead of
        // snapping to the raw cursor (which fought the easing near the edges). It also tells
        // the other pane of a comparison where this one is looking.
        viewer->moveMagnifyingGlassTo(QPoint(static_cast<int>(position.x()), static_cast<int>(position.y())));

    if (viewer->render->hasLoadedComic()) {
        if (viewer->showGoToFlowAnimation->state() != QPropertyAnimation::Running) {
            // The manual cut owns the pointer: the flow would rise over the frozen
            // page and take the clicks meant for its lines.
            if (Configuration::getConfiguration().getDisableShowOnMouseOver() == false &&
                !viewer->isWebtoonLineCutActive()) {
                if (viewer->goToFlow->isVisible()) {
                    QPoint gtfPos = viewer->goToFlow->mapFrom(this->viewer, event->pos());
                    if (gtfPos.y() < 0 || gtfPos.x() < 0 || gtfPos.x() > viewer->goToFlow->width()) // TODO this extra check is for Mavericks (mouseMove over goToFlowGL seems to be broken)
                        viewer->animateHideGoToFlow();
                    // goToFlow->hide();
                } else if (!viewer->magnifyingGlassShown) {
                    // Don't pop up the bottom page-selection bar while the
                    // magnifying glass is active: it prevents magnifying that area.
                    int umbral = (viewer->width() - viewer->goToFlow->width()) / 2;
                    if ((position.y() > viewer->height() - 15) && (position.x() > umbral) && (position.x() < viewer->width() - umbral)) {

                        viewer->animateShowGoToFlow();
                        viewer->hideCursorTimer->stop();
                    }
                }
            }
        }

        if (viewer->drag) {
            int currentPosY = viewer->verticalScrollBar()->sliderPosition();
            int currentPosX = viewer->horizontalScrollBar()->sliderPosition();
            viewer->verticalScrollBar()->setSliderPosition(currentPosY + (dragLatestPosition.y() - position.y()));
            viewer->horizontalScrollBar()->setSliderPosition(currentPosX + (dragLatestPosition.x() - position.x()));
            dragLatestPosition = position;
        }
    }
}
