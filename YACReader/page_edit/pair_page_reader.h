#ifndef YACREADER_PAGE_EDIT_PAIR_PAGE_READER_H
#define YACREADER_PAGE_EDIT_PAIR_PAGE_READER_H

#include <QByteArray>
#include <QObject>
#include <QStringList>
#include <QVector>

class CompressedArchive;

namespace YACReader {
namespace PageEdit {

// The pages of the two files of a comparison, read on a worker thread.
//
// The reader opens both archives and keeps them open there. Unlike the reader
// window, which unpacks a whole comic into memory, the comparison only asks for
// the pages it is showing, so a thousand-page pair costs no more than a pair of
// small ones.
class PairPageReader : public QObject
{
    Q_OBJECT
public:
    explicit PairPageReader(QObject *parent = nullptr);
    ~PairPageReader() override;

public slots:
    // Lists the pages of both files, in reading order. The names are what the
    // alignment matches; the error is already translated. `token` comes back on
    // every signal, so a late answer of a comparison that has been replaced is not
    // taken for one of the current one.
    void open(const QString &leftPath, const QString &rightPath, int token);
    // Reads one page. `side` is 0 for the original and 1 for the copy.
    void readPage(int side, int page, int token);
    // Reads one page and decodes it, for the full page on screen. The bytes are
    // still reported, so the rail gets its thumbnail from the same read.
    void readPageForView(int side, int page, int token);
    void close();

signals:
    void opened(int token, const QStringList &leftNames, const QStringList &rightNames, const QString &error);
    void pageReady(int token, int side, int page, const QByteArray &bytes);
    void pageImageReady(int token, int side, int page, const QImage &image);
    void pageFailed(int token, int side, int page);

private:
    struct Side {
        CompressedArchive *archive = nullptr;
        // Page N on screen is entry `indexes[N]` of the archive, the same mapping
        // FileComic uses, so a comparison walks the pages in reading order.
        QVector<quint32> indexes;
        QStringList names;
    };

    bool openSide(Side &side, const QString &path, QString *error);
    void closeSide(Side &side);

    Side left;
    Side right;
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_PAIR_PAGE_READER_H
