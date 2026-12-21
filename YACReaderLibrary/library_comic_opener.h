#ifndef LIBRARYCOMICOPENER_H
#define LIBRARYCOMICOPENER_H

#include "yacreader_global.h"

#include <QStringList>

class ComicDB;
class QString;

namespace YACReader {

bool openComic(const ComicDB &comic,
               unsigned long long libraryId,
               const QString &path,
               OpenComicSource source);

// compare: the arguments `openComicPair` hands to the reader. `leftRoot` is the comic the
// reader opens the usual way; `rightRoot` travels as its own option so the right pane resolves
// the comic against the library root instead of the folder the comic happens to be in. The
// pair is flagged as coming from the library, which is what lets the reader run the duplicate
// detection on its own.
QStringList compareComicPairArguments(const ComicDB &left,
                                      unsigned long long leftLibraryId,
                                      const QString &leftRoot,
                                      const ComicDB &right,
                                      unsigned long long rightLibraryId,
                                      const QString &rightRoot);

// compare: opens `left` in the reader and `right` beside it, in the same window. `leftRoot`
// and `rightRoot` are the roots of the libraries the two comics belong to, so either one can
// come from a different library.
bool openComicPair(const ComicDB &left,
                   unsigned long long leftLibraryId,
                   const QString &leftRoot,
                   const ComicDB &right,
                   unsigned long long rightLibraryId,
                   const QString &rightRoot);

// page-edit: the reader opens `left` the usual way, at `leftRoot`, and then puts
// `rightPath` beside it in the pair window. The right file is named by its
// absolute path: a copy can sit anywhere, including outside the library.
QStringList cutComparePairArguments(const ComicDB &left,
                                    unsigned long long leftLibraryId,
                                    const QString &leftRoot,
                                    const QString &rightPath,
                                    int rightPage = 0);

bool openCutComparePair(const ComicDB &left,
                        unsigned long long leftLibraryId,
                        const QString &leftRoot,
                        const QString &rightPath,
                        int rightPage = 0);

bool openComicInThirdPartyApp(const QString &command,
                              const QString &path);

}

#endif // LIBRARYCOMICOPENER_H
