#ifndef COMPRESSED_ARCHIVE_H
#define COMPRESSED_ARCHIVE_H

#include "../common/archive_solid.h"

#include <QObject>

class ExtractDelegate;

class QLibrary;
#include <QList>
#include <QMap>
#include <QString>

struct SevenZipInterface;

class MyCodecs;

class CompressedArchive : public QObject
{
    Q_OBJECT
public:
    explicit CompressedArchive(const QString &filePath, QObject *parent = 0);
    ~CompressedArchive();

signals:

public slots:
    int getNumFiles();
    int getNumEntries();
    QList<QByteArray> getAllData(const QVector<quint32> &indexes, ExtractDelegate *delegate = 0);
    QByteArray getRawDataAtIndex(int index);
    QList<QString> getFileNames();
    bool isValid();
    bool toolsLoaded();
    // Whether the opened archive stores its entries as one solid stream. The
    // 7z backend asks the archive; a backend that cannot tell says Unknown.
    ArchiveSolid isSolid() const;

private:
    SevenZipInterface *szInterface;

    QLibrary *sevenzLib;
    bool loadFunctions();
    bool tools;
    bool valid;
    QList<QString> files;
    QList<qint32> offsets;
    QMap<qint32, qint32> indexesToPages;

    void setupFilesNames();
    QVector<quint32> translateIndexes(const QVector<quint32> &indexes);

    friend class MyCodecs;
};

#endif // COMPRESSED_ARCHIVE_H
