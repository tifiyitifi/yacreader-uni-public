#include "comic.h"
#include "comic_db.h"

#include <QBuffer>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QPdfWriter>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

class ComicFirstPageTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void opensFolderComics_data();
    void opensFolderComics();
    void namesFolderPagesByTheirFiles();
    void namesArchivePagesByTheirEntries();
    void loadsTheLastReadPage_data();
    void loadsTheLastReadPage();
#ifndef NO_PDF
    void opensLibraryPdfs_data();
    void opensLibraryPdfs();
#endif

private:
    QTemporaryDir dir;
    QString folderPath;
    QString archivePath;
    QString pdfPath;
};

namespace {

constexpr int pageCount = 5;
constexpr int atSavedPage = -1;

QList<int> openedPages(Comic &comic)
{
    QSignalSpy openAt(&comic, &Comic::openAt);
    comic.process();

    QList<int> pages;
    for (const QList<QVariant> &arguments : std::as_const(openAt)) {
        pages << arguments.at(0).toInt();
    }
    return pages;
}

void writeBlankPdf(const QString &path)
{
    QPdfWriter pdf(path);
    QPainter painter(&pdf);
    for (int page = 1; page < pageCount; ++page) {
        pdf.newPage();
    }
}

quint32 crc32(const QByteArray &data)
{
    quint32 crc = 0xFFFFFFFF;
    for (const auto byte : data) {
        crc ^= static_cast<quint8>(byte);
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320 : crc >> 1;
        }
    }
    return ~crc;
}

// A ZIP archive with stored (uncompressed) entries, enough for the 7zip backend.
QByteArray storedZip(const QList<QPair<QString, QByteArray>> &entries)
{
    QByteArray archive;
    QByteArray centralDirectory;
    QDataStream out(&archive, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    QDataStream central(&centralDirectory, QIODevice::WriteOnly);
    central.setByteOrder(QDataStream::LittleEndian);

    for (const auto &[name, data] : entries) {
        const auto fileName = name.toUtf8();
        const auto crc = crc32(data);
        const auto offset = static_cast<quint32>(archive.size());

        out << quint32(0x04034b50) << quint16(20) << quint16(0) << quint16(0) << quint16(0) << quint16(0x21)
            << crc << quint32(data.size()) << quint32(data.size()) << quint16(fileName.size()) << quint16(0);
        out.writeRawData(fileName.constData(), fileName.size());
        out.writeRawData(data.constData(), data.size());

        central << quint32(0x02014b50) << quint16(20) << quint16(20) << quint16(0) << quint16(0) << quint16(0) << quint16(0x21)
                << crc << quint32(data.size()) << quint32(data.size()) << quint16(fileName.size()) << quint16(0) << quint16(0)
                << quint16(0) << quint16(0) << quint32(0) << offset;
        central.writeRawData(fileName.constData(), fileName.size());
    }

    const auto centralOffset = static_cast<quint32>(archive.size());
    out.writeRawData(centralDirectory.constData(), centralDirectory.size());
    out << quint32(0x06054b50) << quint16(0) << quint16(0) << quint16(entries.size()) << quint16(entries.size())
        << quint32(centralDirectory.size()) << centralOffset << quint16(0);

    return archive;
}

QByteArray pagePng()
{
    QImage image(10, 10, QImage::Format_RGB32);
    image.fill(Qt::white);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

}

void ComicFirstPageTest::initTestCase()
{
    // every Comic reads bookmarks.yacr from the settings path
    QStandardPaths::setTestModeEnabled(true);

    QVERIFY(dir.isValid());
    folderPath = dir.filePath("folder");
    archivePath = dir.filePath("comic.cbz");
    pdfPath = dir.filePath("comic.pdf");

    QVERIFY(QDir().mkpath(folderPath));
    QImage page(10, 10, QImage::Format_RGB32);
    page.fill(Qt::white);
    for (int number = 1; number <= pageCount; ++number) {
        QVERIFY(page.save(dir.filePath(QStringLiteral("folder/%1.png").arg(number))));
    }

    // A real archive for the page-name test; load() only checks that the file
    // exists, so the bookmark tests do not read it.
    {
        const QByteArray png = pagePng();
        QList<QPair<QString, QByteArray>> entries;
        // Written out of order on purpose: the reader's natural sort is what
        // decides the reading order, not the archive directory.
        for (int number = pageCount; number >= 1; --number) {
            entries.append({ QStringLiteral("book/page%1.png").arg(number), png });
        }
        QFile archive(archivePath);
        QVERIFY(archive.open(QIODevice::WriteOnly));
        archive.write(storedZip(entries));
    }

    writeBlankPdf(pdfPath);
}

void ComicFirstPageTest::opensFolderComics_data()
{
    QTest::addColumn<int>("requestedPage");
    QTest::addColumn<int>("savedPage");
    QTest::addColumn<int>("expectedPage");

    QTest::newRow("saved on a middle page") << atSavedPage << 2 << 2;
    QTest::newRow("saved on the last page") << atSavedPage << pageCount - 1 << pageCount - 1;
    QTest::newRow("saved past the last page") << atSavedPage << pageCount << 0;
    QTest::newRow("saved before the start") << atSavedPage << -1 << 0;
    QTest::newRow("requested middle page") << 2 << 3 << 2;
    QTest::newRow("requested past the last page") << pageCount << 2 << 0;
    QTest::newRow("requested before the start") << -2 << 2 << 0;
}

void ComicFirstPageTest::opensFolderComics()
{
    QFETCH(int, requestedPage);
    QFETCH(int, savedPage);
    QFETCH(int, expectedPage);

    FolderComic comic;
    QVERIFY(comic.load(folderPath, requestedPage));
    comic.bm->setLastPage(savedPage, QImage());

    QCOMPARE(openedPages(comic), QList<int> { expectedPage });
}

void ComicFirstPageTest::namesFolderPagesByTheirFiles()
{
    FolderComic comic;
    QVERIFY(comic.load(folderPath));
    comic.process();

    QCOMPARE(comic.numPages(), unsigned(pageCount));
    for (int page = 0; page < pageCount; ++page) {
        QCOMPARE(comic.pageFileName(page), QStringLiteral("%1.png").arg(page + 1));
    }
    QCOMPARE(comic.pageFileName(pageCount), QString());
    QCOMPARE(comic.pageFileName(-1), QString());
}

void ComicFirstPageTest::namesArchivePagesByTheirEntries()
{
    FileComic comic;
    QVERIFY(comic.load(archivePath));
    comic.process();

    QCOMPARE(comic.numPages(), unsigned(pageCount));
    // The full entry, directories included: only the display strips them.
    for (int page = 0; page < pageCount; ++page) {
        QCOMPARE(comic.pageFileName(page), QStringLiteral("book/page%1.png").arg(page + 1));
    }
    QCOMPARE(comic.pageFileName(pageCount), QString());
}

void ComicFirstPageTest::loadsTheLastReadPage_data()
{
    // currentPage counts from 1, pages from 0
    QTest::addColumn<int>("currentPage");
    QTest::addColumn<int>("expectedLastPage");

    QTest::newRow("on page 3") << 3 << 2;
    QTest::newRow("removed from the Reading special list") << 0 << 0;
    QTest::newRow("negative progress from a sync client") << -5 << 0;
}

void ComicFirstPageTest::loadsTheLastReadPage()
{
    QFETCH(int, currentPage);
    QFETCH(int, expectedLastPage);

    ComicDB comicDB;
    comicDB.info.currentPage = currentPage;

    FileComic fileComic;
    QVERIFY(fileComic.load(archivePath, comicDB));
    QCOMPARE(fileComic.bm->getLastPage(), expectedLastPage);

#ifndef NO_PDF
    PDFComic pdfComic;
    QVERIFY(pdfComic.load(pdfPath, comicDB));
    QCOMPARE(pdfComic.bm->getLastPage(), expectedLastPage);
#endif
}

#ifndef NO_PDF
void ComicFirstPageTest::opensLibraryPdfs_data()
{
    QTest::addColumn<int>("currentPage");
    QTest::addColumn<int>("expectedPage");

    QTest::newRow("on page 3") << 3 << 2;
    QTest::newRow("finished") << pageCount << pageCount - 1;
    QTest::newRow("removed from the Reading special list") << 0 << 0;
    QTest::newRow("negative progress from a sync client") << -5 << 0;
    QTest::newRow("progress past the last page") << pageCount + 1 << 0;
}

void ComicFirstPageTest::opensLibraryPdfs()
{
    QFETCH(int, currentPage);
    QFETCH(int, expectedPage);

    ComicDB comicDB;
    comicDB.info.currentPage = currentPage;

    PDFComic comic;
    QVERIFY(comic.load(pdfPath, comicDB));

    QCOMPARE(openedPages(comic), QList<int> { expectedPage });
}
#endif

QTEST_GUILESS_MAIN(ComicFirstPageTest)

#include "main.moc"
