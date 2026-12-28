#ifndef YACREADER_COMPARE_DUPL_SESSION_STORE_H
#define YACREADER_COMPARE_DUPL_SESSION_STORE_H

#include <QString>

namespace YACReader {
namespace Compare {
namespace Dupl {

class Session;

// The analysis pairs of one pair of comics, kept next to the reader's settings instead of in a
// library: the reader has no database, and nothing of this belongs in one. Export marks, the
// preview order and exported files are runtime data (dupl_export_plan.cpp), not written here.
//
// The file is named after both comics and the pages are keyed by book, so opening the same two
// comics again finds the pairs of the last time even if the panes were swapped. The books are
// read back in the order the caller is using now: a session stored as (A, B) and opened as
// (B, A) is turned around on load.

// 16 hex characters that name one comic: a SHA-1 of its size, modification time, absolute
// folder and file name. The library's content hash is not available here, and those fields
// tell two files apart without reading them, including two books with the same name.
QString sessionBookKey(const QString &absolutePath);

// `<directory>/<key>-<key>.json`, the two keys sorted so the name does not depend on which book
// was on the left.
QString sessionFilePath(const QString &directory, const QString &pathA, const QString &pathB);

// Writes the file (the directory is created) and reports whether it was written.
bool saveSession(const Session &session, const QString &filePath);

// Reads a file into `session`, whose books must already be set: they decide which way round the
// stored pages are read. A missing, damaged or unrelated file returns false and leaves the
// session alone.
bool loadSession(Session &session, const QString &filePath);

}
}
}

#endif // YACREADER_COMPARE_DUPL_SESSION_STORE_H
