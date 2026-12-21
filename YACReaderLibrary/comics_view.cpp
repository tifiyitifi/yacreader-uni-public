#include "comics_view.h"

#include "QsLog.h"
#include "comic.h"
#include "comic_db.h"
#include "comic_files_manager.h"
#include "comic_info_object.h"

#include <QAction>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QQmlContext>
#include <QQuickView>

#include <algorithm>
#include <utility>

namespace {
// The QML view is a native child window: Qt delivers keys to it, but the shortcuts of the
// window's actions are matched against the active widget window, which is not this one, so
// they never fire while the grid has the focus. Look the sequence up among the actions that
// belong to the window and trigger the first one that is enabled, the way Qt would.
bool triggerWindowShortcut(QWidget *window, const QKeyEvent *key)
{
    if (window == nullptr)
        return false;

    const QKeySequence sequence(key->keyCombination());
    if (sequence.isEmpty())
        return false;

    const auto actions = window->findChildren<QAction *>();
    for (auto *action : actions) {
        if (!action->isEnabled() || action->shortcutContext() != Qt::WindowShortcut)
            continue;
        if (!action->shortcuts().contains(sequence))
            continue;

        // An action that was never added to a widget of this window (a context menu built on
        // demand, for instance) has no shortcut to honour here.
        const auto objects = action->associatedObjects();
        const bool belongs = std::any_of(objects.cbegin(), objects.cend(), [window](QObject *object) {
            const auto *widget = qobject_cast<QWidget *>(object);
            return widget != nullptr && (widget == window || window->isAncestorOf(widget));
        });
        if (!belongs)
            continue;

        // The action can open a modal dialog: trigger it once the key event is over, so the
        // dialog does not start a nested event loop inside the filter.
        QMetaObject::invokeMethod(action, "trigger", Qt::QueuedConnection);
        return true;
    }

    return false;
}
}

ComicsView::ComicsView(QWidget *parent)
    : QWidget(parent), model(nullptr), comicInfo(nullptr)
{
    qmlRegisterType<ComicModel>("com.yacreader.ComicModel", 1, 0, "ComicModel");
    qmlRegisterType<ComicInfoObject>("com.yacreader.ComicInfo", 1, 0, "ComicInfo");

    // QML renders into its own native window. A QQuickWidget would make Qt compose the whole
    // library window through RHI and copy its full backing store on every repaint (QTBUG-120565),
    // which makes the library slow on large screens.
    view = new QQuickView();

    view->setResizeMode(QQuickView::SizeRootObjectToView);
    connect(
            view, &QQuickView::statusChanged, this,
            [=, this](QQuickView::Status status) {
                if (status == QQuickView::Error) {
                    QLOG_ERROR() << view->errors();
                }
            });

    // No parent: the QML based views add the container to their layout
    container = QWidget::createWindowContainer(view);
    container->setFocusPolicy(Qt::StrongFocus);
    view->installEventFilter(this);

    comicInfo = new ComicInfoObject();
    QQmlContext *ctxt = view->rootContext();

    ctxt->setContextProperty("comic", comicInfo);
    ctxt->setContextProperty("comicInfo", comicInfo);

    ctxt->setContextProperty("comic_info_index", 0);

    setAcceptDrops(true);
}

ComicsView::~ComicsView()
{
    // Views that do not show QML (e.g. the classic view) never add the container to a layout
    if (container->parentWidget() == nullptr)
        delete container;
}

bool ComicsView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == view && event->type() == QEvent::KeyPress && !forwardingKey) {
        auto *key = static_cast<QKeyEvent *>(event);

        if (key->modifiers() != Qt::NoModifier) {
            // The grid accepts every Ctrl/Shift key in its own Keys.onPressed handler, so a
            // window action has to be found before QML sees the key.
            if (triggerWindowShortcut(window(), key))
                return true;
        } else {
            // QML gets the navigation keys first: Return opens a folder card, which is not
            // something a window action can do. If it leaves the key alone, the same key goes
            // on to the window actions, which keeps Delete and V working in the grid.
            forwardingKey = true;
            QCoreApplication::sendEvent(view, event);
            forwardingKey = false;

            if (event->isAccepted())
                return true;
            if (triggerWindowShortcut(window(), key))
                return true;
        }
    }

    if (watched == view && event->type() == QEvent::MouseButtonPress) {
        // A click does not give keyboard focus to an embedded child window (Windows only
        // activates the top-level window), so move the focus to the view here.
        if (!container->hasFocus())
            container->setFocus(Qt::MouseFocusReason);
        else if (QGuiApplication::focusWindow() != view)
            view->requestActivate();
    }

    return QWidget::eventFilter(watched, event);
}

void ComicsView::setModel(ComicModel *m)
{
    model = m;
}

void ComicsView::reloadContent()
{
    if (model != nullptr) {
        model->reload();
        updateInfoForIndex(currentIndex().row());
    }
}

void ComicsView::revealComic(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    scrollTo(index, QAbstractItemView::PositionAtCenter);
    setCurrentIndex(index);
}

void ComicsView::updateInfoForIndex(int index)
{
    QQmlContext *ctxt = view->rootContext();

    // Clear the member before destroying the object. Deleting it notifies
    // QML and can re-enter this method; an invalid index must also not leave a
    // dangling pointer that is deleted again when the next comic is selected.
    delete std::exchange(comicInfo, nullptr);

    if ((index < 0) || (index >= model->rowCount())) {
        ctxt->setContextProperty("comic", nullptr);
        ctxt->setContextProperty("comicInfo", nullptr);
        ctxt->setContextProperty("comic_info_index", -1);
        return;
    }

    const auto modelIndex = model->index(index, 0);
    comicInfo = new ComicInfoObject(model->record(modelIndex), model->isFavorite(modelIndex));

    ctxt->setContextProperty("comic", comicInfo);
    ctxt->setContextProperty("comicInfo", comicInfo);

    ctxt->setContextProperty("comic_info_index", index);
}

bool ComicsView::canImportDrop(const QDropEvent *event) const
{
    if (model != nullptr && model->canDropMimeData(event->mimeData(), event->proposedAction(), 0, 0, QModelIndex()))
        return true;

    QLOG_TRACE() << "dragEnterEvent";
    if (event->mimeData()->hasUrls() && event->dropAction() == Qt::CopyAction) {
        const auto urlList = event->mimeData()->urls();
        QString currentPath;
        for (const auto &url : urlList) {
            // comics or folders are accepted, folders' content is validate in dropEvent (avoid any lag before droping)
            currentPath = url.toLocalFile();
            if (Comic::fileIsComic(currentPath) || QFileInfo(currentPath).isDir())
                return true;
        }
    }

    return false;
}

void ComicsView::dragEnterEvent(QDragEnterEvent *event)
{
    if (canImportDrop(event))
        event->acceptProposedAction();
}

void ComicsView::dropEvent(QDropEvent *event)
{
    importDrop(event);
}

void ComicsView::importDrop(QDropEvent *event)
{
    QLOG_DEBUG() << "drop" << event->dropAction();

    bool validAction = event->dropAction() == Qt::CopyAction; // || event->dropAction() & Qt::MoveAction;  TODO move

    if (event->mimeData()->hasUrls() && validAction) {

        QList<QPair<QString, QString>> droppedFiles = ComicFilesManager::getDroppedFiles(event->mimeData()->urls());

        if (event->dropAction() == Qt::CopyAction) {
            QLOG_DEBUG() << "copy :" << droppedFiles;
            emit copyComicsToCurrentFolder(droppedFiles);
        } else if (event->dropAction() & Qt::MoveAction) {
            QLOG_DEBUG() << "move :" << droppedFiles;
            emit moveComicsToCurrentFolder(droppedFiles);
        }

        event->acceptProposedAction();
    }
}
