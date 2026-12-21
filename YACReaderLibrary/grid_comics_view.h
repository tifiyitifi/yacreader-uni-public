#ifndef GRID_COMICS_VIEW_H
#define GRID_COMICS_VIEW_H

#include "comic_db.h"
#include "comics_view.h"
#include "themable.h"

#include <QLabel>
#include <QModelIndex>
#include <QPersistentModelIndex>
#include <QVariantMap>

#include <memory>
#include <optional>

class QAbstractListModel;
class QItemSelectionModel;
class QQmlContext;
class QTimer;

class YACReaderToolBarStretch;
class YACReaderComicsSelectionHelper;
class YACReaderComicInfoHelper;
class GridContentModel;
struct GridListCard;
class FolderModel;
struct Folder;
class ComicInfoObject;

// values relative to visible cells
const unsigned int YACREADER_MIN_GRID_ZOOM_WIDTH = 156;
const unsigned int YACREADER_MAX_GRID_ZOOM_WIDTH = 312;

// GridView cells
const unsigned int YACREADER_MIN_CELL_CUSTOM_HEIGHT = 295;
const unsigned int YACREADER_MIN_CELL_CUSTOM_WIDTH = 185;

// Covers
const unsigned int YACREADER_MAX_COVER_HEIGHT = 236;
const unsigned int YACREADER_MIN_COVER_WIDTH = YACREADER_MIN_GRID_ZOOM_WIDTH;

// visible cells (realCell in qml), grid cells size is used to create faux inner margings
const unsigned int YACREADER_MIN_ITEM_HEIGHT = YACREADER_MAX_COVER_HEIGHT + 51; // 51 is the height of the bottom rectangle used for title and other info
const unsigned int YACREADER_MIN_ITEM_WIDTH = YACREADER_MIN_COVER_WIDTH;

class GridComicsView : public ComicsView, protected Themable
{
    Q_OBJECT
    Q_PROPERTY(ComicModel *rootContinueReadingModel READ rootContinueReadingModel NOTIFY rootContinueReadingModelChanged)
    Q_PROPERTY(bool rootFolder READ isRootFolder NOTIFY rootFolderChanged)
    Q_PROPERTY(bool globalContinueReadingEnabled READ isGlobalContinueReadingEnabled NOTIFY globalContinueReadingEnabledChanged)
    Q_PROPERTY(bool currentComicBannerVisible READ isCurrentComicBannerVisible NOTIFY currentComicBannerVisibleChanged)
    Q_PROPERTY(int focusedFolderRow READ focusedFolderRow NOTIFY focusedFolderChanged)
    Q_PROPERTY(QVariantMap focusedFolderInfo READ folderInfoForFocusedFolder NOTIFY focusedFolderChanged)
    Q_PROPERTY(QVariantMap currentLocationInfo READ locationInfo NOTIFY currentLocationInfoChanged)
    Q_PROPERTY(bool hasComicSelection READ hasComicSelection NOTIFY comicSelectionStateChanged)
    Q_PROPERTY(int selectedComicCount READ selectedComicCount NOTIFY selectedComicsInfoChanged)
    Q_PROPERTY(QVariantMap selectedComicsInfo READ selectedComicsInfo NOTIFY selectedComicsInfoChanged)
    // locate-in-library: the comic the grid has to scroll to and mark. The row is -1 when
    // there is no highlight; `locateRevision` bumps on every request so asking twice for
    // the same comic starts the frame again.
    Q_PROPERTY(int locateSourceRow READ locateSourceRow NOTIFY locateChanged)
    Q_PROPERTY(int locateRevision READ locateRevision NOTIFY locateChanged)
public:
    explicit GridComicsView(QWidget *parent = nullptr);
    ComicModel *rootContinueReadingModel() const;
    bool isRootFolder() const;
    bool isGlobalContinueReadingEnabled() const;
    bool isCurrentComicBannerVisible() const;
    int focusedFolderRow() const;
    QVariantMap folderInfoForFocusedFolder() const;
    QVariantMap locationInfo() const;
    bool hasComicSelection() const;
    int selectedComicCount() const;
    QVariantMap selectedComicsInfo() const;
    int locateSourceRow() const;
    int locateRevision() const;
    void setFolderModel(FolderModel *model, const QModelIndex &folderIndex, const QString &rootName = { }, const QVariantMap &libraryInfo = { });
    void clearFolderModel();
    // A source load reads the rows first and then names the folder they belong to. While the
    // rows are read the grid must not follow them: the reset that lands with the folder is
    // the one rebuild of the grid the change gets.
    void suspendContentResets();
    void setCurrentList(const QModelIndex &listIndex);
    void setModel(ComicModel *model) override;
    void setRootContinueReadingModel(std::unique_ptr<ComicModel> model);
    void clearRootContinueReadingModel();
    void reloadRootContinueReadingModel();

    Q_INVOKABLE void requestOpenLibraryFolder();
    Q_INVOKABLE void openFolder(int viewRow);
    Q_INVOKABLE void openListCard(int viewRow);
    void setListCards(const QList<GridListCard> &cards);
    // The cards the grid is showing, or -1 when it is not showing cards.
    int cardCount() const;
    Q_INVOKABLE void focusItem(int viewRow);
    Q_INVOKABLE void clearFolderFocus();
    Q_INVOKABLE void selectComicRange(int from, int to);
    // The row the pointer clicked last is the current comic, apart from the selection: it is
    // the one the "current comic" actions and the info panel work on.
    Q_INVOKABLE void setCurrentViewRow(int viewRow);
    Q_INVOKABLE int viewRowForComicRow(int sourceRow) const;
    Q_INVOKABLE void setGridColumnCount(int columns);
    Q_INVOKABLE int nearestSelectableRow(int viewRow, int direction) const;
    Q_INVOKABLE void openContinueReadingComic(int sourceRow);
    Q_INVOKABLE void requestContinueReadingComicContextMenu(const QPoint &point, int sourceRow);

protected:
    void applyTheme(const Theme &theme) override;
    ~GridComicsView() override;
    void setToolBar(QToolBar *toolBar) override;
    void releaseToolBar() override;
    void saveViewConfig() override;
    void setCurrentIndex(const QModelIndex &index) override;
    QModelIndex currentIndex() override;
    QItemSelectionModel *selectionModel() override;
    void scrollTo(const QModelIndex &mi, QAbstractItemView::ScrollHint hint) override;
    void revealComic(const QModelIndex &index) override;
    void toFullScreen() override;
    void toNormal() override;
    void updateConfig(QSettings *settings) override;
    void enableFilterMode(bool enabled) override;
    QByteArray getMimeDataFromSelection();
    void updateCurrentComicView() override;
    void focusComicsNavigation(Qt::FocusReason reason) override;
    void reloadContent() override;
    ContentViewState captureViewState() const override;
    void restoreViewState(const ContentViewState &state) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

public slots:
    // ComicsView
    void setShowMarks(bool show) override;
    void selectAll() override;
    void selectIndex(int index) override;
    void triggerOpenCurrentComic();
    void updateSettings();
    void updateBannerSettings();
    void updateBackgroundConfig();
    void updateInfoPanelVisibility();

protected slots:
    // QML - double clicked item
    void activateItem(int viewRow);

    // QML - rating
    void rate(int index, int rating);
    // QML - dragManager
    void startDrag();
    // QML - dropManager
    bool canDropUrls(const QList<QUrl> &urls, Qt::DropAction action);
    bool canDropImage(const QList<QUrl> &urls);
    bool canDropFormats(const QStringList &formats);
    void droppedFiles(const QList<QUrl> &urls, Qt::DropAction action);
    void droppedImageAt(const QList<QUrl> &urls, int viewRow);
    void droppedComicsForResortingAt(const QString &data, int index);
    // QML - context menu
    void requestItemContextMenu(const QPoint &point, int viewRow);

    void setCoversSize(int width);
    void updateCoversSizeInContext(int width, QQmlContext *ctxt);

    void updateCurrentComicBanner();

    void applyPendingViewState();

    virtual void showEvent(QShowEvent *event) override;

signals:
    void onScrollToOrigin();
    void folderSelected(const QModelIndex &index);
    void openFolderContextMenu(const QPoint &point, const Folder &folder);
    // a card of the grid of a folder of lists; `listType` is the ReadingListModel::TypeList of its row
    void listCardOpened(int listType, qulonglong id);
    // a folder card of a directory page: the library and the folder it opens
    void directoryCardOpened(const QString &libraryPath, qulonglong folderId);
    void openContinueReadingComicContextMenu(const QPoint &point, const ComicDB &comic);
    void comicSelectionStateChanged(bool hasSelection);
    void selectedComicsInfoChanged();
    void rootContinueReadingModelChanged();
    void rootFolderChanged();
    void globalContinueReadingEnabledChanged();
    void currentComicBannerVisibleChanged();
    void focusedFolderChanged();
    void currentLocationInfoChanged();
    void locateChanged();
    void openLibraryFolderRequested();

private:
    // Writes the row counts of the model, of the grid content model and of the QML grid, so a
    // page that stops following one of them says which side is wrong. Debug logging only.
    void logGridRows(const char *why);

    QSettings *settings;
    QToolBar *toolbar;
    QWidget *coverSizeSliderWidget;
    QSlider *coverSizeSlider;
    QAction *coverSizeSliderAction;
    // Created by setToolBar, after the constructor connects to the selection helper.
    QAction *showInfoAction = nullptr;
    QAction *showInfoSeparatorAction;
    QAction *startSeparatorAction;

    bool filterEnabled;

    YACReaderComicsSelectionHelper *selectionHelper;
    YACReaderComicInfoHelper *comicInfoHelper;
    GridContentModel *contentModel;
    std::unique_ptr<ComicModel> rootContinueReadingModelStorage;
    bool rootFolder = false;
    bool globalContinueReadingEnabled = true;
    bool currentComicBannerVisible = false;
    QPersistentModelIndex focusedFolderIndex;
    QVariantMap focusedFolderInfo;
    // the focused card of a folder of lists, else -1
    int focusedListCardRow = -1;
    QVariantMap currentLocationInfo;
    // locate-in-library: the row the frame marks, -1 when none; the revision restarts it
    int locateRow = -1;
    int locateCount = 0;
    QTimer *viewStateTimer;
    std::optional<ContentViewState> pendingViewState;
    QMetaObject::Connection modelDataChangedConnection;
    QMetaObject::Connection modelFavoritesChangedConnection;

    ComicDB currentComic;
    ComicInfoObject *currentComicInfo = nullptr;
    void publishCurrentComic(QQmlContext *ctxt);

    void closeEvent(QCloseEvent *event) override;
    void createCoverSizeSliderWidget();
    QVariantMap makeFolderInfo(const Folder &folder, const QVariant &cover) const;
    void updateCurrentListIcon();
    void setFocusedFolder(int viewRow);
    void clearFocusedFolder();
    int viewRowForItem(const ContentItemRef &item) const;

    // Zoom slider labels (for theming)
    QLabel *smallZoomLabel;
    QLabel *bigZoomLabel;
};

#endif // GRID_COMICS_VIEW_H
