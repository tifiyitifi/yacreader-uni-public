#ifndef __COMIC_H
#define __COMIC_H
#include "archive_solid.h"
#include "bookmarks.h"
#include "extract_delegate.h"

#include <QByteArray>
#include <QImage>
#include <QMap>
#include <QtCore>

#ifndef NO_PDF
#include "pdf_comic.h"
#endif // NO_PDF
class ComicDB;
class CompressedArchive;

namespace YACReaderEpub {
struct PageIndex;
struct ScanInfo;
}

// #define EXTENSIONS_LITERAL << ".jpg" << ".jpeg" << ".png" << ".gif" << ".tiff" << ".tif" << ".bmp" //Comic::getSupportedImageLiteralFormats()
class Comic : public QObject
{
    Q_OBJECT

protected:
    // Comic pages, one QPixmap for each file.
    QVector<QByteArray> _pages;
    // The name each page has inside its source: the archive entry, or the image
    // file of a folder. Empty for a format whose pages have no name of their own
    // (a PDF renders one document). Filled by the loader that builds _pages.
    QStringList _pageFileNames;
    QVector<bool> _loadedPages;
    // QVector<uint> _sizes;
    int _index;
    QString _path;
    bool _loaded;

    // open the comic at this point
    int _firstPage = -1;

    bool _isPDF;

    bool _invalidated;

    bool _errorOpening;

    void resolveFirstPage();

public:
    static const QStringList imageExtensions;
    static const QStringList literalImageExtensions;
    static const QStringList comicExtensions;
    static const QStringList literalComicExtensions;

    Bookmarks *bm;

    // Constructors
    Comic();
    Comic(const QString &pathFile, int atPage = -1);
    ~Comic();
    void setup();
    // Load pages from file
    virtual bool load(const QString &path, int atPage = -1) = 0;
    virtual bool load(const QString &path, const ComicDB &comic);

    /*void loadFromFile(const QString & pathFile);
                void loadFromDir(const QString & pathDir);
                void loadFromPDF(const QString & pathPDF);*/
    int nextPage();
    int previousPage();
    void setIndex(unsigned int index);
    unsigned int getIndex() { return _index; };
    unsigned int numPages() { return _pages.size(); }
    // QPixmap * currentPage();
    bool loaded();
    // QPixmap * operator[](unsigned int index);
    QVector<QByteArray> *getRawData() { return &_pages; }
    QByteArray getRawPage(int page) const;
    // The name of `page` inside its source (archive entry or image file), as the
    // loader saw it in reading order. Empty when the source names no page or the
    // index is out of range.
    QString pageFileName(int page) const;
    bool pageIsLoaded(int page);

    // Whether this kind of comic can read one page on its own, and that page as
    // the bytes the sequential loader would have produced. Called from the
    // reader's scan worker, not from the loader's thread: it must only read the
    // path and the page table the header pass built. False by default: a PDF
    // renders through one document, so the sequential loader stays in charge.
    virtual bool canLoadPageOnDemand() const { return false; }
    virtual QByteArray loadPageOnDemand(int page)
    {
        Q_UNUSED(page)
        return QByteArray();
    }

    // check if the comic has failed loading
    bool hasBeenAnErrorOpening();

    static QStringList getSupportedImageFormats();
    static QStringList getSupportedImageLiteralFormats();

    static bool fileIsComic(const QString &path);
    static bool fileIsEpub(const QString &path);
    static QList<QString> findValidComicFiles(const QList<QUrl> &list);
    static QList<QString> findValidComicFilesInFolder(const QString &path);

public slots:
    void loadFinished();
    // webtoon: the thumbnail is the band the reader was looking at, not the
    // whole strip; -1 means the whole page.
    void setBookmark(int index, int top = -1, int bottom = -1);
    void removeBookmark(int index);
    void saveBookmarks();
    void checkIsBookmark(int index);
    void updateBookmarkImage(int);
    void setPageLoaded(int page);
    void invalidate();
    virtual void process() { };

signals:
    void invalidated();
    void destroyed();
    void imagesLoaded();
    void imageLoaded(int index);
    void imageLoaded(int index, const QByteArray &image);
    void pageChanged(int index);
    void openAt(int index);
    void numPages(unsigned int numPages);
    // The archive backend could tell whether the file is a solid archive. An
    // unknown backend emits nothing; the reader must not guess in that case.
    void archiveSolidKnown(bool solid);
    void errorOpening();
    void errorOpening(QString);
    void crcErrorFound(QString);
    // the page could not be extracted, its data will never be loaded
    void pageFailed(int index);
    void isBookmark(bool);
    void bookmarksUpdated();
    void isCover();
    void isLast();
};

class FileComic : public Comic, public ExtractDelegate
{
    Q_OBJECT

private:
    QList<QVector<quint32>> getSections(int &sectionIndex);
    QVector<quint32> _pageArchiveIndexes;
    QHash<quint32, QVector<int>> _archiveIndexToPages;

public:
    FileComic();
    FileComic(const QString &path, int atPage = -1);
    ~FileComic();
    bool load(const QString &path, int atPage = -1);
    bool load(const QString &path, const ComicDB &comic);
    static QList<QString> filter(const QList<QString> &src);
    // The pages the reader shows, in reading order, as indexes into
    // CompressedArchive::getFileNames() / getRawDataAtIndex(). load() uses the
    // same mapping, so page N here is page N on screen.
    static QVector<quint32> pageArchiveIndexes(const QList<QString> &archiveFileNames);
    static bool isSupportedImage(const QString &fileName, const QStringList &supportedExtensions);
    static YACReaderEpub::PageIndex epubPageIndex(const QStringList &fileNames, CompressedArchive &archive);
    static YACReaderEpub::ScanInfo epubScanInfo(const QStringList &fileNames, CompressedArchive &archive, int coverPage);

    // One page, read through an archive of its own so a jump does not wait for
    // the sequential loader to reach it. See `Comic::loadPageOnDemand`.
    bool canLoadPageOnDemand() const override;
    QByteArray loadPageOnDemand(int page) override;

    // ExtractDelegate
    void fileExtracted(int index, const QByteArray &rawData);
    void crcError(int index);
    void unknownError(int index);
    bool isCancelled();

public slots:

    void process();
};

class FolderComic : public Comic
{
    Q_OBJECT

private:
    // The files that make the book, in reading order (the natural sort the loader
    // uses). Kept so a jump can read one of them without waiting for the loader.
    QStringList _pagePaths;

public:
    FolderComic();
    FolderComic(const QString &path, int atPage = -1);
    ~FolderComic();

    bool load(const QString &path, int atPage = -1) override;
    bool canLoadPageOnDemand() const override;
    QByteArray loadPageOnDemand(int page) override;

public slots:

    void process();
};

#ifndef NO_PDF
class PDFComic : public Comic
{
    Q_OBJECT

private:
// pdf
#if defined Q_OS_MACOS && defined USE_PDFKIT
    std::unique_ptr<MacOSXPDFComic> pdfComic;
#elif defined USE_PDFIUM
    std::unique_ptr<PdfiumComic> pdfComic;
#else
    std::unique_ptr<Poppler::Document> pdfComic;
#endif
    void renderPage(int page);

    // void run();

public:
    PDFComic();
    PDFComic(const QString &path, int atPage = -1);
    ~PDFComic();

    bool load(const QString &path, int atPage = -1);
    bool load(const QString &path, const ComicDB &comic);

public slots:

    void process();
};
#endif // NO_PDF
class FactoryComic
{
public:
    static Comic *newComic(const QString &path);
};
#endif
