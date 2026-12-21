#ifndef YACREADER_PAGE_EDIT_WRITER_H
#define YACREADER_PAGE_EDIT_WRITER_H

#include "page_edit_slice.h"

#include <QList>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>

namespace YACReader {
namespace PageEdit {

// What kind of file the source is, for the two places that have to agree on what
// can be written: the save dialog (which says so before asking) and the writer
// (which refuses). A folder comic keeps its pages in files, a PDF and an EPUB in
// a format of their own; those three are outside the stored-zip writer. Every
// other archive is readable, so it can be repacked.
enum class SourceKind {
    Zip,
    // Any other container the decompression backend can read: .cbr, .rar, .cb7,
    // .7z, .cbt, .tar and .arj. Their pages come out as bytes, so the copy is
    // written as a zip even though the source container cannot be produced.
    OtherArchive,
    Folder,
    Pdf,
    Epub,
    Other,
    Missing,
};

SourceKind sourceKindFor(const QString &path);
// True for the containers the stored-zip writer can produce from: a zip source,
// and any other archive, which is repacked as a zip.
bool sourceKindIsWritable(SourceKind kind);
// The extension the copy gets, without the dot: "cbz" for a rar/cb7/cbt source,
// the source's own extension for a zip one, empty when nothing can be written.
// A .cbr book is a comic, so its copy is a .cbz and not a bare .zip.
QString outputSuffixFor(const QString &sourcePath);

// Why a copy could not be written. The caller turns this into a translated
// sentence; `detail` carries the technical part that goes to the log.
enum class WriteResult {
    Ok,
    UnsupportedSource,
    SourceUnreadable,
    NoPagesKept,
    PageUnreadable,
    TooManyEntries,
    TooLarge,
    WriteFailed,
    VerifyFailed,
    RenameFailed,
    // The reader asked to stop; the temporary file was removed.
    Cancelled,
};

struct WriteRequest {
    // A comic the reader can open. A .cbz or .zip file is written as it is; any
    // other archive (.cbr, .rar, .cb7, .7z, .cbt, .tar, .arj) is repacked, and
    // its pages come out as a zip. Folder comics, PDFs and EPUBs are refused in
    // this phase.
    QString sourcePath;
    // Where the copy goes, ending in .cbz or .zip. The caller resolves it with
    // page_edit_naming, which asks outputSuffixFor() for the extension.
    QString outputPath;
    // 0-based page indexes in the order the reader shows them. Sorted here, so
    // the caller can pass the selection in any order.
    QList<int> keepPages;
    // Called after each page is written, from the thread that calls this.
    std::function<void(int done, int total)> progress;
    // Read before every page when the work runs on another thread, so the reader
    // can stop a long write and still get a clean state.
    std::shared_ptr<std::atomic_bool> cancelled;
    // Called with the temporary archive before the read-back check. It exists
    // so a fixture can make the check fail; production callers leave it empty.
    std::function<void(const QString &)> beforeVerify;
};

struct WriteOutcome {
    WriteResult result = WriteResult::Ok;
    QString detail;
    QString outputPath;
    int writtenPages = 0;
    qint64 writtenBytes = 0;

    bool ok() const { return result == WriteResult::Ok; }
};

// Writes a new archive with the kept pages of a comic. The source is only read:
// the copy is built in a temporary file next to `outputPath`, read back to check
// that it holds exactly the kept pages, and renamed into place last.
WriteOutcome writeEditedCopy(const WriteRequest &request);

// The sliced-page variant: every unit is composed from the source pages it
// names and written as a PNG entry. Used when the copy is made from the virtual
// pages of a sliced webtoon, where no archive entry holds one page. The source
// is still only read, and the same temporary-file/read-back/rename contract
// applies.
struct SliceWriteRequest {
    QString sourcePath;
    QString outputPath;
    QVector<SliceUnit> units;
    std::function<void(int done, int total)> progress;
    std::shared_ptr<std::atomic_bool> cancelled;
    // Called with the temporary archive before the read-back check. It exists
    // so a fixture can make the check fail; production callers leave it empty.
    std::function<void(const QString &)> beforeVerify;
};

WriteOutcome writeSlicedCopy(const SliceWriteRequest &request);

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_WRITER_H
