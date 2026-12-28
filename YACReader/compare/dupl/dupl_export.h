#ifndef YACREADER_COMPARE_DUPL_EXPORT_H
#define YACREADER_COMPARE_DUPL_EXPORT_H

#include "dupl_export_settings.h"

#include <QSet>
#include <QString>

namespace YACReader {
namespace Compare {
namespace Dupl {

// The folder an export writes to before the reader chooses a different one. Separate exports
// follow their own comic; a merged export follows the left comic like the old merge followed
// book A.
QString defaultExportDirectory(ExportSlot slot, const QString &leftPath, const QString &rightPath);

// The name an export uses when the settings leave the file name empty.
QString defaultExportFileName(ExportSlot slot, const QString &leftPath, const QString &rightPath);

// The folder and file name after applying the settings and adding ".cbz" when it is missing.
QString resolvedExportDirectory(const ExportDestination &destination, ExportSlot slot,
                                const QString &leftPath, const QString &rightPath);
QString resolvedExportFileName(const ExportDestination &destination, ExportSlot slot,
                               const QString &leftPath, const QString &rightPath);

// Empty is valid and asks for the automatic name. A custom name cannot contain a path
// separator or a character Windows refuses in a file name.
bool exportFileNameIsValid(const QString &requested);
QString exportFileNameProblem(const QString &requested);

// The first free name in `directory`, with " (2)", " (3)" added before the extension when the
// requested name is already taken. An existing file is never replaced.
QString freeExportFilePath(const QString &directory, const QString &fileName,
                           const QSet<QString> &reserved = QSet<QString>());

// The entry name of a page written by an export that has to number its pages. The width is the
// number of digits of the exported page count, never fewer than two: 7 pages use 01..07, 100
// pages use 001..100. `number` is one-based and no larger than `total`.
QString exportedPageName(int number, int total, const QString &suffix);

}
}
}

#endif // YACREADER_COMPARE_DUPL_EXPORT_H
