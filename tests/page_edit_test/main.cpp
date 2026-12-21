#include "compressed_archive.h"
#include "data_base_management.h"
#include "page_edit_marks.h"
#include "page_edit_naming.h"
#include "page_edit_overlay.h"
#include "page_edit_plan.h"
#include "page_edit_plan_history.h"
#include "page_edit_plan_store.h"
#include "page_edit_segments.h"
#include "page_edit_writer.h"
#include "pair_alignment.h"
#include "pair_verifier.h"
#include "yacreader_global.h"
#include "zip_writer.h"

#include <QBuffer>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <atomic>
#include <memory>
#include <optional>

using namespace YACReader::PageEdit;

namespace {

// A comic with `pages` one-line jpeg entries named p1.jpg .. pN.jpg. The bytes
// are not an image: the reader never decodes them when copying, it only keeps
// the entry name and its bytes.
bool writeComic(const QString &path, int pages)
{
    YACReader::ZipWriter writer;
    if (!writer.open(path)) {
        return false;
    }
    for (int page = 1; page <= pages; ++page) {
        const QByteArray bytes = QByteArray("page-") + QByteArray::number(page);
        if (!writer.addFile(QStringLiteral("p%1.jpg").arg(page), bytes)) {
            return false;
        }
    }
    return writer.close();
}

// One page, 40 px wide and three 40-px bands: red, blue, green. The slice
// writer decodes it, unlike writeComic's page, so the bands can be checked.
bool writeBandedComic(const QString &path)
{
    QImage page(40, 120, QImage::Format_RGB32);
    page.fill(Qt::white);
    QPainter painter(&page);
    painter.fillRect(0, 0, 40, 40, QColor(220, 30, 30));
    painter.fillRect(0, 40, 40, 40, QColor(30, 30, 220));
    painter.fillRect(0, 80, 40, 40, QColor(30, 200, 30));
    painter.end();

    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly) || !page.save(&buffer, "PNG")) {
        return false;
    }

    YACReader::ZipWriter writer;
    if (!writer.open(path)) {
        return false;
    }
    return writer.addFile(QStringLiteral("p1.png"), bytes) && writer.close();
}

} // namespace

class PageEditTest : public QObject
{
    Q_OBJECT

private slots:
    void marksAreKeptPerBook();
    void marksAreClampedToThePageCount();
    void nameIsTheSourceNamePlusTheFirstFreeNumber();
    void editingAnEditedCopyDoesNotStackTheSuffix();
    void countsAndUnknownTagsReachTheName();
    void patternWithoutIndexNeverOverwrites();
    void writerKeepsTheKeptPagesAndTheirNames();
    void writerRefusesWhatItCannotCopy();
    void segmentsOpenAndClose();
    void segmentsClampToThePageCount();
    void cutSegmentsAreRemovedAndSplit();
    void planHistoryStartsAtTheOpenedPlanAndRecordsEdits();
    void undoAndRedoWalkTheSteps();
    void anEditAfterUndoTruncatesTheTail();
    void identicalStateIsNotRecorded();
    void theOldestStepIsDroppedAtTheLimit();
    void jumpToReachesAnyStep();
    void removalMarksAreListedAsRuns();
    void rulesSelectThePages();
    void planStoreRoundTrip();
    void planStoreAdoptsTheOldFile();
    void planStoreListsTheCopiesItSaved();
    void planStorePrunesPlansOfMissingFiles();
    void planStoreUsesTheLibraryDatabase();
    void planStoreKeepsACopyOnlyTheFileKnows();
    void pairAlignmentSkipsThePagesTheCopyLacks();
    void pairAlignmentReportsAPageTheCopyOnlyHas();
    void pairAlignmentResynchronisesAfterARenamedPage();
    void pairAlignmentOnUnrelatedBooksPairsNothing();
    void pairVerifierCountsTheDifferencesAndTheMissingPages();
    void markBadgeSitsWhereTheReaderPutIt();
    void markBadgeStaysInsideTheWindow();
    void sourceKindTellsWhatCanBeWritten();
    void repackingACbrWritesACbz();
    void writerStopsWhenCancelled();
    void slicedWriterComposesTheBandsItIsGiven();
    void aFailedSlicedWriteLeavesNoPartBehind();
    void aFailedSlicedVerificationLeavesNoPartBehind();
    void aFailedPlainVerificationLeavesNoPartBehind();
    void aCancelDuringVerificationLeavesNoPartBehind();
};

void PageEditTest::marksAreKeptPerBook()
{
    Marks marks;
    QVERIFY(marks.toggle(QStringLiteral("C:/comics/a.cbz"), 2));
    QVERIFY(marks.toggle(QStringLiteral("C:/comics/a.cbz"), 5));
    QVERIFY(marks.toggle(QStringLiteral("C:/comics/b.cbz"), 0));

    QVERIFY(marks.contains(QStringLiteral("C:/comics/a.cbz"), 5));
    QCOMPARE(marks.count(QStringLiteral("C:/comics/a.cbz")), 2);
    QCOMPARE(marks.total(), 3);
    QCOMPARE(marks.filesWithMarks(), 2);
    QCOMPARE(marks.pages(QStringLiteral("C:/comics/a.cbz")), QList<int>({ 2, 5 }));

    // Toggling the same page twice leaves no empty book behind.
    QVERIFY(!marks.toggle(QStringLiteral("C:/comics/b.cbz"), 0));
    QCOMPARE(marks.filesWithMarks(), 1);

    marks.clearBook(QStringLiteral("C:/comics/a.cbz"));
    QVERIFY(marks.isEmpty());
}

void PageEditTest::marksAreClampedToThePageCount()
{
    Marks marks;
    marks.setMarked(QStringLiteral("C:/comics/a.cbz"), 1, true);
    marks.setMarked(QStringLiteral("C:/comics/a.cbz"), 9, true);
    marks.clampToPageCount(QStringLiteral("C:/comics/a.cbz"), 5);

    QCOMPARE(marks.pages(QStringLiteral("C:/comics/a.cbz")), QList<int>({ 1 }));
}

void PageEditTest::nameIsTheSourceNamePlusTheFirstFreeNumber()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    NameRequest request;
    request.directory = directory.path();
    request.sourcePath = directory.filePath(QStringLiteral("示例漫画.cbz"));
    request.totalPages = 10;
    request.removedPages = 2;

    NameOutcome first = renderName(request);
    QVERIFY(first.valid);
    QCOMPARE(first.relativePath, QStringLiteral("示例漫画-edit-1.cbz"));
    QCOMPARE(first.index, 1);

    QFile taken(directory.filePath(QStringLiteral("示例漫画-edit-1.cbz")));
    QVERIFY(taken.open(QIODevice::WriteOnly));
    taken.close();

    const NameOutcome second = renderName(request);
    QVERIFY(second.valid);
    QCOMPARE(second.relativePath, QStringLiteral("示例漫画-edit-2.cbz"));
}

void PageEditTest::editingAnEditedCopyDoesNotStackTheSuffix()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString source = directory.filePath(QStringLiteral("book-edit-1.cbz"));
    QFile file(source);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();

    NameRequest request;
    request.directory = directory.path();
    request.sourcePath = source;
    const NameOutcome outcome = renderName(request);
    QVERIFY(outcome.valid);
    QCOMPARE(outcome.relativePath, QStringLiteral("book-edit-2.cbz"));
}

void PageEditTest::countsAndUnknownTagsReachTheName()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    NameRequest request;
    request.directory = directory.path();
    request.sourcePath = directory.filePath(QStringLiteral("book.zip"));
    request.pattern = QStringLiteral("{name}-{kept}of{pages}[_{titel}]");
    request.totalPages = 10;
    request.removedPages = 2;

    const NameOutcome outcome = renderName(request);
    QVERIFY(outcome.valid);
    // The extension is inherited from the source, not from the template.
    QCOMPARE(outcome.relativePath, QStringLiteral("book-8of10_{titel}.zip"));
    QCOMPARE(outcome.unknownTags, QStringList({ QStringLiteral("titel") }));
}

void PageEditTest::patternWithoutIndexNeverOverwrites()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString source = directory.filePath(QStringLiteral("book.cbz"));
    QFile file(source);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();

    const QString exact = directory.filePath(QStringLiteral("book-copy.cbz"));
    QFile existing(exact);
    QVERIFY(existing.open(QIODevice::WriteOnly));
    existing.close();

    NameRequest request;
    request.directory = directory.path();
    request.sourcePath = source;
    request.pattern = QStringLiteral("{name}-copy");

    const NameOutcome outcome = renderName(request);
    QVERIFY(outcome.valid);
    QCOMPARE(outcome.path, directory.filePath(QStringLiteral("book-copy_2.cbz")));
}

void PageEditTest::writerKeepsTheKeptPagesAndTheirNames()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString source = directory.filePath(QStringLiteral("book.cbz"));
    QVERIFY(writeComic(source, 5));

    WriteRequest request;
    request.sourcePath = source;
    request.outputPath = directory.filePath(QStringLiteral("book-edit-1.cbz"));
    request.keepPages = { 4, 0, 2 }; // out of order on purpose

    int lastDone = 0;
    request.progress = [&lastDone](int done, int) { lastDone = done; };

    const WriteOutcome outcome = writeEditedCopy(request);
    QVERIFY2(outcome.ok(), qPrintable(outcome.detail));
    QCOMPARE(outcome.writtenPages, 3);
    QVERIFY(outcome.writtenBytes > 0);
    QCOMPARE(lastDone, 3);
    QVERIFY(!QFile::exists(request.outputPath + QStringLiteral(".part")));

    CompressedArchive copy(request.outputPath);
    QVERIFY(copy.isValid());
    QCOMPARE(copy.getFileNames(),
             QList<QString>({ QStringLiteral("p1.jpg"), QStringLiteral("p3.jpg"), QStringLiteral("p5.jpg") }));
    QCOMPARE(copy.getRawDataAtIndex(0), QByteArray("page-1"));
    QCOMPARE(copy.getRawDataAtIndex(2), QByteArray("page-5"));

    // The original is untouched.
    CompressedArchive original(source);
    QVERIFY(original.isValid());
    QCOMPARE(original.getFileNames().size(), 5);
}

void PageEditTest::writerRefusesWhatItCannotCopy()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    // A file that is not an archive the reader knows how to unpack.
    const QString other = directory.filePath(QStringLiteral("book.docx"));
    QFile otherFile(other);
    QVERIFY(otherFile.open(QIODevice::WriteOnly));
    otherFile.write("x");
    otherFile.close();

    WriteRequest request;
    request.sourcePath = other;
    request.outputPath = directory.filePath(QStringLiteral("book-edit-1.cbz"));
    request.keepPages = { 0 };
    QCOMPARE(writeEditedCopy(request).result, WriteResult::UnsupportedSource);

    // The writer only produces zips: a copy named .cbr would be a zip that
    // claims to be rar, so the output name is refused too.
    const QString source = directory.filePath(QStringLiteral("book.cbz"));
    QVERIFY(writeComic(source, 3));
    request.sourcePath = source;
    request.outputPath = directory.filePath(QStringLiteral("book-edit-1.cbr"));
    QCOMPARE(writeEditedCopy(request).result, WriteResult::UnsupportedSource);
    QVERIFY(!QFileInfo::exists(request.outputPath));

    request.outputPath = directory.filePath(QStringLiteral("book-edit-1.cbz"));
    request.keepPages.clear();
    QCOMPARE(writeEditedCopy(request).result, WriteResult::NoPagesKept);

    request.keepPages = { 9 };
    QCOMPARE(writeEditedCopy(request).result, WriteResult::SourceUnreadable);
    QVERIFY(!QFile::exists(request.outputPath));
    QVERIFY(!QFile::exists(request.outputPath + QStringLiteral(".part")));
}

// A rar/cb7/cbt book cannot be written back, but its pages can be repacked. The
// fixture is a zip named .cbr: the backend reads the bytes, not the extension, so
// this exercises exactly the path a real RAR takes.
void PageEditTest::repackingACbrWritesACbz()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString zip = directory.filePath(QStringLiteral("book.cbz"));
    QVERIFY(writeComic(zip, 5));
    const QString source = directory.filePath(QStringLiteral("book.cbr"));
    QVERIFY(QFile::copy(zip, source));

    QCOMPARE(sourceKindFor(source), SourceKind::OtherArchive);
    QCOMPARE(outputSuffixFor(source), QStringLiteral("cbz"));

    // The name follows the output, not the source.
    NameRequest name;
    name.directory = directory.path();
    name.sourcePath = source;
    name.outputSuffix = outputSuffixFor(source);
    const NameOutcome rendered = renderName(name);
    QVERIFY(rendered.valid);
    QCOMPARE(rendered.relativePath, QStringLiteral("book-edit-1.cbz"));

    WriteRequest request;
    request.sourcePath = source;
    request.outputPath = rendered.path;
    request.keepPages = { 0, 2 };
    const WriteOutcome outcome = writeEditedCopy(request);
    QVERIFY2(outcome.ok(), qPrintable(outcome.detail));
    QCOMPARE(outcome.writtenPages, 2);

    CompressedArchive copy(request.outputPath);
    QVERIFY(copy.isValid());
    QCOMPARE(copy.getFileNames(), QList<QString>({ QStringLiteral("p1.jpg"), QStringLiteral("p3.jpg") }));

    // The rar is untouched.
    QVERIFY(QFileInfo::exists(source));
    QCOMPARE(QFileInfo(source).size(), QFileInfo(zip).size());
}

void PageEditTest::segmentsOpenAndClose()
{
    const QString path = QStringLiteral("C:/comics/a.cbz");
    Segments segments;

    // A first range stays open until `O`.
    QVERIFY(segments.setIn(path, 2));
    QCOMPARE(segments.openRangeStart(path), 2);
    QCOMPARE(segments.closedRangeCount(path), 0);

    // `I` again moves the open in point instead of opening a second range.
    QVERIFY(segments.setIn(path, 4));
    QCOMPARE(segments.openRangeStart(path), 4);
    QCOMPARE(segments.ranges(path).size(), 1);

    // An out point before the in point is refused and leaves the range open.
    QVERIFY(!segments.setOut(path, 1));
    QVERIFY(segments.openRangeStart(path) >= 0);

    QVERIFY(segments.setOut(path, 6));
    QCOMPARE(segments.closedRangeCount(path), 1);
    QCOMPARE(segments.openRangeStart(path), -1);
    QCOMPARE(segments.ranges(path).first().length(), 3);

    // A closed range followed by `I` opens a second one.
    QVERIFY(segments.setIn(path, 10));
    QVERIFY(segments.setOut(path, 12));
    QCOMPARE(segments.closedRangeCount(path), 2);
    QCOMPARE(segments.ranges(path).size(), 2);

    // `O` without an open range moves the end of the range that holds the page.
    QVERIFY(segments.setOut(path, 13));
    QCOMPARE(segments.ranges(path).last().last, 13);

    // Ranges are kept per book.
    QVERIFY(segments.ranges(QStringLiteral("C:/comics/b.cbz")).isEmpty());
}

void PageEditTest::segmentsClampToThePageCount()
{
    const QString path = QStringLiteral("C:/comics/a.cbz");
    Segments segments;
    segments.setIn(path, 1);
    segments.setOut(path, 4);
    segments.setIn(path, 8);
    segments.setOut(path, 9);

    segments.clampToPageCount(path, 6);
    QCOMPARE(segments.ranges(path).size(), 1);
    QCOMPARE(segments.ranges(path).first().first, 1);
    QCOMPARE(segments.ranges(path).first().last, 4);

    // An open range past the end is dropped with the book.
    segments.setIn(path, 9);
    segments.clampToPageCount(path, 6);
    QCOMPARE(segments.openRangeStart(path), -1);
}

void PageEditTest::cutSegmentsAreRemovedAndSplit()
{
    const QString path = QStringLiteral("C:/comics/a.cbz");
    Segments segments;
    QVERIFY(segments.setIn(path, 0));
    QVERIFY(segments.setOut(path, 2));
    QVERIFY(segments.setIn(path, 4));
    QVERIFY(segments.setOut(path, 6));
    QVERIFY(segments.setIn(path, 9));

    // A split inside the first range leaves the head where it was and puts the
    // tail right after it.
    QVERIFY(segments.splitRangeAt(path, 0, 2, 1));
    QList<Range> ranges = segments.ranges(path);
    QCOMPARE(ranges.size(), 4);
    QCOMPARE(ranges.at(0).first, 0);
    QCOMPARE(ranges.at(0).last, 0);
    QCOMPARE(ranges.at(1).first, 1);
    QCOMPARE(ranges.at(1).last, 2);
    QCOMPARE(ranges.at(2).first, 4);
    QCOMPARE(ranges.at(2).last, 6);
    QCOMPARE(ranges.at(3).first, 9);
    QVERIFY(!ranges.at(3).closed());

    // The last page is a split point too, so a range of two pages can be cut in
    // half: the page on screen becomes the first page of the second half.
    QVERIFY(segments.splitRangeAt(path, 1, 2, 2));
    ranges = segments.ranges(path);
    QCOMPARE(ranges.size(), 5);
    QCOMPARE(ranges.at(1).first, 1);
    QCOMPARE(ranges.at(1).last, 1);
    QCOMPARE(ranges.at(2).first, 2);
    QCOMPARE(ranges.at(2).last, 2);

    // The first page is not a split, an open range is not a split, and a range
    // that is not there is not a split either.
    QVERIFY(!segments.splitRangeAt(path, 1, 1, 1));
    QVERIFY(!segments.splitRangeAt(path, 2, 2, 2));
    QVERIFY(!segments.splitRangeAt(path, 7, 8, 7));
    QVERIFY(!segments.splitRangeAt(path, 9, -1, 9));

    // Removal is exact: both bounds have to name a range in the model.
    QVERIFY(segments.removeRange(path, 1, 1));
    QCOMPARE(segments.ranges(path).size(), 4);
    QVERIFY(!segments.removeRange(path, 1, 1));
    QVERIFY(segments.removeRange(path, 9, -1));

    // The last removal drops the book instead of leaving an empty list.
    QCOMPARE(segments.ranges(path).size(), 3);
    QVERIFY(segments.removeRange(path, 0, 0));
    QVERIFY(segments.removeRange(path, 2, 2));
    QVERIFY(segments.removeRange(path, 4, 6));
    QVERIFY(segments.ranges(path).isEmpty());
}

void PageEditTest::planHistoryStartsAtTheOpenedPlanAndRecordsEdits()
{
    PlanSnapshot opened;
    opened.ranges = { Range { 0, 2 } };

    PlanHistory history;
    history.reset(opened);
    QCOMPARE(history.count(), 1);
    QCOMPARE(history.currentIndex(), 0);
    QVERIFY(!history.canUndo());
    QVERIFY(!history.canRedo());
    QVERIFY(history.step(0).kind == PlanEditKind::Open);
    QVERIFY(history.step(0).state == opened);

    PlanSnapshot marked = opened;
    marked.removed.insert(4);
    QVERIFY(history.record(PlanEditKind::MarkPage, marked, 4));
    QCOMPARE(history.count(), 2);
    QCOMPARE(history.currentIndex(), 1);
    QVERIFY(history.canUndo());
    QVERIFY(!history.canRedo());
    QVERIFY(history.step(1).kind == PlanEditKind::MarkPage);
    QCOMPARE(history.step(1).page, 4);
    QVERIFY(history.step(1).state == marked);
}

void PageEditTest::undoAndRedoWalkTheSteps()
{
    PlanSnapshot opened;
    opened.ranges = { Range { 0, 1 } };
    PlanSnapshot second = opened;
    second.ranges = { Range { 0, 0 }, Range { 1, 1 } };
    PlanSnapshot third = second;
    third.removed.insert(5);

    PlanHistory history;
    history.reset(opened);
    QVERIFY(history.record(PlanEditKind::SplitRange, second, 1, Range { 0, 1 }));
    QVERIFY(history.record(PlanEditKind::MarkPage, third, 5));

    const std::optional<PlanSnapshot> back = history.undo();
    QVERIFY(back.has_value());
    QVERIFY(*back == second);
    QCOMPARE(history.currentIndex(), 1);
    QVERIFY(history.canUndo());
    QVERIFY(history.canRedo());

    const std::optional<PlanSnapshot> openedAgain = history.undo();
    QVERIFY(openedAgain.has_value());
    QVERIFY(*openedAgain == opened);
    QCOMPARE(history.currentIndex(), 0);
    QVERIFY(!history.canUndo());

    // At the first step there is nothing behind it.
    QVERIFY(!history.undo().has_value());

    const std::optional<PlanSnapshot> forward = history.redo();
    QVERIFY(forward.has_value());
    QVERIFY(*forward == second);
    QCOMPARE(history.currentIndex(), 1);

    const std::optional<PlanSnapshot> last = history.redo();
    QVERIFY(last.has_value());
    QVERIFY(*last == third);
    QVERIFY(!history.canRedo());
    QVERIFY(!history.redo().has_value());
}

void PageEditTest::anEditAfterUndoTruncatesTheTail()
{
    PlanSnapshot opened;
    PlanSnapshot first = opened;
    first.removed.insert(1);
    PlanSnapshot second = first;
    second.removed.insert(2);
    PlanSnapshot replaced = first;
    replaced.ranges = { Range { 3, 4 } };

    PlanHistory history;
    history.reset(opened);
    QVERIFY(history.record(PlanEditKind::MarkPage, first, 1));
    QVERIFY(history.record(PlanEditKind::MarkPage, second, 2));
    QVERIFY(history.undo().has_value());
    QCOMPARE(history.currentIndex(), 1);
    QVERIFY(history.canRedo());

    // The plan changed after walking back: the step that was ahead is gone.
    QVERIFY(history.record(PlanEditKind::SetIn, replaced, 3));
    QCOMPARE(history.count(), 3);
    QCOMPARE(history.currentIndex(), 2);
    QVERIFY(!history.canRedo());
    QVERIFY(history.step(2).state == replaced);
}

void PageEditTest::identicalStateIsNotRecorded()
{
    PlanSnapshot opened;
    opened.removed.insert(2);

    PlanHistory history;
    history.reset(opened);
    // The same plan came out of the edit (the mark was already there): no step,
    // no second state, and nothing new to walk back to.
    QVERIFY(!history.record(PlanEditKind::MarkPage, opened, 2));
    QCOMPARE(history.count(), 1);
    QCOMPARE(history.currentIndex(), 0);
    QVERIFY(!history.canUndo());
}

void PageEditTest::theOldestStepIsDroppedAtTheLimit()
{
    PlanHistory history;
    history.reset(PlanSnapshot());
    for (int page = 0; page < 150; ++page) {
        PlanSnapshot state;
        for (int marked = 0; marked <= page; ++marked) {
            state.removed.insert(marked);
        }
        QVERIFY(history.record(PlanEditKind::MarkPage, state, page));
    }

    // One state of the opened plan and 150 edits do not fit in 100 steps: the
    // oldest 51 are dropped, and the current step stays the newest.
    QCOMPARE(history.count(), PlanHistory::Limit);
    QCOMPARE(history.currentIndex(), PlanHistory::Limit - 1);
    QCOMPARE(history.step(0).state.removed.size(), 51);
    QCOMPARE(history.step(history.count() - 1).state.removed.size(), 150);

    // Walking all the way back reaches the oldest step still held, not an empty
    // history.
    for (int step = history.count() - 1; step > 0; --step) {
        QVERIFY(history.undo().has_value());
    }
    QCOMPARE(history.currentIndex(), 0);
    QCOMPARE(history.step(0).state.removed.size(), 51);
    QVERIFY(!history.canUndo());
}

void PageEditTest::jumpToReachesAnyStep()
{
    PlanSnapshot opened;
    PlanSnapshot first = opened;
    first.removed.insert(1);
    PlanSnapshot second = first;
    second.removed.insert(2);

    PlanHistory history;
    history.reset(opened);
    QVERIFY(history.record(PlanEditKind::MarkPage, first, 1));
    QVERIFY(history.record(PlanEditKind::MarkPage, second, 2));

    // Jumping straight to a step applies exactly that step's plan; the current
    // step moves with it, so the next edit truncates from there.
    const std::optional<PlanSnapshot> jumped = history.jumpTo(0);
    QVERIFY(jumped.has_value());
    QVERIFY(*jumped == opened);
    QCOMPARE(history.currentIndex(), 0);
    QVERIFY(history.canRedo());
    QVERIFY(!history.jumpTo(0).has_value());
    QVERIFY(!history.jumpTo(-1).has_value());
    QVERIFY(!history.jumpTo(3).has_value());

    const std::optional<PlanSnapshot> forward = history.jumpTo(2);
    QVERIFY(forward.has_value());
    QVERIFY(*forward == second);
    QCOMPARE(history.currentIndex(), 2);
    QVERIFY(!history.canRedo());
}

void PageEditTest::removalMarksAreListedAsRuns()
{
    // Consecutive marked pages are one row; a gap starts the next.
    const QList<Range> runs = pageRuns({ 7, 8, 9, 12, 14, 15 });
    QCOMPARE(runs.size(), 3);
    QCOMPARE(runs.at(0).first, 7);
    QCOMPARE(runs.at(0).last, 9);
    QCOMPARE(runs.at(1).first, 12);
    QCOMPARE(runs.at(1).last, 12);
    QCOMPARE(runs.at(2).first, 14);
    QCOMPARE(runs.at(2).last, 15);
    QVERIFY(pageRuns(QList<int>()).isEmpty());

    // One list holds both kinds, in reading order; an in/out range comes before
    // a removal run that starts on the same page.
    const QList<CutSegment> rows = buildCutSegments({ Range { 12, 20 }, Range { 0, 1 }, Range { 24, -1 } },
                                                    { 2, 3, 4, 12, 13 });
    QCOMPARE(rows.size(), 5);
    QCOMPARE(rows.at(0).range.first, 0);
    QVERIFY(!rows.at(0).removal);
    QCOMPARE(rows.at(1).range.first, 2);
    QVERIFY(rows.at(1).removal);
    QCOMPARE(rows.at(1).range.last, 4);
    QCOMPARE(rows.at(2).range.first, 12);
    QVERIFY(!rows.at(2).removal);
    QCOMPARE(rows.at(3).range.first, 12);
    QVERIFY(rows.at(3).removal);
    QCOMPARE(rows.at(3).range.last, 13);
    QCOMPARE(rows.at(4).range.first, 24);
    QVERIFY(!rows.at(4).removal);
    QVERIFY(!rows.at(4).range.closed());
}

void PageEditTest::rulesSelectThePages()
{
    const QString path = QStringLiteral("C:/comics/a.cbz");
    Segments segments;
    segments.setIn(path, 1);
    segments.setOut(path, 3);
    segments.setIn(path, 5);
    segments.setOut(path, 5);

    QSet<int> removed;
    removed.insert(5);
    removed.insert(7);

    // Keep the ranges, ignore the removal marks.
    const Selection keep = buildSelection(segments, removed, path, 9, CutRule::KeepRanges);
    QVERIFY(keep.valid);
    QCOMPARE(keep.keep, QList<int>({ 1, 2, 3, 5 }));
    QCOMPARE(keep.drop, QList<int>({ 0, 4, 6, 7, 8 }));

    // Keep the ranges and subtract the mark inside them.
    const Selection minus = buildSelection(segments, removed, path, 9, CutRule::KeepRangesMinusRemoved);
    QVERIFY(minus.valid);
    QCOMPARE(minus.keep, QList<int>({ 1, 2, 3 }));

    // Remove only: the ranges are ignored.
    const Selection remove = buildSelection(segments, removed, path, 9, CutRule::RemoveOnly);
    QVERIFY(remove.valid);
    QCOMPARE(remove.keep, QList<int>({ 0, 1, 2, 3, 4, 6, 8 }));

    // An open range is ignored and reported.
    Segments open = segments;
    open.setIn(path, 7);
    const Selection withOpen = buildSelection(open, removed, path, 9, CutRule::KeepRanges);
    QVERIFY(withOpen.valid);
    QCOMPARE(withOpen.keep, keep.keep);
    QVERIFY(!withOpen.warnings.isEmpty());

    // A rule whose marks do not exist cannot be used.
    QVERIFY(!buildSelection(Segments(), removed, path, 9, CutRule::KeepRanges).valid);
    QVERIFY(!buildSelection(segments, QSet<int>(), path, 9, CutRule::RemoveOnly).valid);
    QVERIFY(!buildSelection(segments, QSet<int>(), path, 0, CutRule::KeepRanges).valid);

    // A range covering the book is a no-op.
    Segments all;
    all.setIn(path, 0);
    all.setOut(path, 8);
    const Selection whole = buildSelection(all, QSet<int>(), path, 9, CutRule::KeepRanges);
    QVERIFY(whole.valid);
    QVERIFY(whole.noOp);
}

void PageEditTest::planStoreRoundTrip()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    PlanStore::setDirectoryForTesting(directory.path());

    const QString comic = directory.filePath(QStringLiteral("book.cbz"));
    QVERIFY(writeComic(comic, 9));

    PlanKey key;
    key.comicPath = comic;

    StoredPlan plan;
    Range range;
    range.first = 2;
    range.last = 5;
    plan.ranges.append(range);
    plan.removed.insert(7);
    plan.lastRule = static_cast<int>(CutRule::RemoveOnly);
    QVERIFY(PlanStore::save(key, plan));

    StoredPlan loaded;
    QVERIFY(PlanStore::load(key, &loaded));
    QCOMPARE(loaded.ranges.size(), 1);
    QCOMPARE(loaded.ranges.first().first, 2);
    QCOMPARE(loaded.ranges.first().last, 5);
    QCOMPARE(loaded.removed, QSet<int>({ 7 }));
    QCOMPARE(loaded.lastRule, static_cast<int>(CutRule::RemoveOnly));

    // Rewriting the file gives it another size and another date. The plan is keyed
    // by the path, so the marks are still there: that is the difference with the
    // old fingerprint key, which silently lost them.
    QFile later(comic);
    QVERIFY(later.open(QIODevice::WriteOnly | QIODevice::Append));
    later.write(" changed");
    later.close();
    StoredPlan replaced;
    QVERIFY(PlanStore::load(key, &replaced));
    QCOMPARE(replaced.removed, QSet<int>({ 7 }));

    PlanStore::clearMarks(key);
    QVERIFY(!QFile::exists(QDir(PlanStore::directory()).filePath(PlanStore::keyFor(comic) + QStringLiteral(".json"))));

    PlanStore::clearDirectoryOverride();
}

void PageEditTest::planStoreAdoptsTheOldFile()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    PlanStore::setDirectoryForTesting(directory.path());

    const QString comic = directory.filePath(QStringLiteral("book.cbz"));
    QVERIFY(writeComic(comic, 9));

    // What the reader wrote before the key changed: a JSON named after the
    // fingerprint of one version of the file, with no `copies` and version 1.
    const QString legacy = directory.filePath(QStringLiteral("legacy-plan.json"));
    QFile file(legacy);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QStringLiteral("{\"version\":1,\"path\":\"%1\",\"ranges\":[{\"first\":1,\"last\":2}],"
                              "\"removed\":[4],\"lastRule\":0}")
                       .arg(QDir::fromNativeSeparators(comic).replace(QLatin1Char('"'), QStringLiteral("\\\"")))
                       .toUtf8());
    file.close();

    PlanKey key;
    key.comicPath = comic;
    StoredPlan loaded;
    QVERIFY(PlanStore::load(key, &loaded));
    QCOMPARE(loaded.removed, QSet<int>({ 4 }));
    QCOMPARE(loaded.ranges.size(), 1);

    // The old file moved to the key of this version, so it is found again next
    // time without searching the whole folder.
    QVERIFY(!QFile::exists(legacy));
    QVERIFY(QFile::exists(QDir(PlanStore::directory()).filePath(PlanStore::keyFor(comic) + QStringLiteral(".json"))));

    PlanStore::clearDirectoryOverride();
}

void PageEditTest::planStoreListsTheCopiesItSaved()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    PlanStore::setDirectoryForTesting(directory.path());

    const QString comic = directory.filePath(QStringLiteral("book.cbz"));
    QVERIFY(writeComic(comic, 9));
    const QString first = directory.filePath(QStringLiteral("book-edit-1.cbz"));
    const QString second = directory.filePath(QStringLiteral("book-edit-2.cbz"));
    QVERIFY(writeComic(first, 4));
    QVERIFY(writeComic(second, 5));

    PlanKey key;
    key.comicPath = comic;

    StoredPlan plan;
    plan.removed.insert(3);
    QVERIFY(PlanStore::save(key, plan));

    SavedCopy older;
    older.path = first;
    older.rule = static_cast<int>(CutRule::RemoveOnly);
    older.keptPages = 4;
    older.sourcePages = 9;
    older.savedAt = 100;
    QVERIFY(PlanStore::addCopy(key, older));

    SavedCopy newer = older;
    newer.path = second;
    newer.rule = static_cast<int>(CutRule::KeepRangesMinusRemoved);
    newer.keptPages = 5;
    newer.savedAt = 200;
    QVERIFY(PlanStore::addCopy(key, newer));

    // Newest first, and the marks are still there: a copy never replaces the plan.
    const QList<SavedCopy> copies = PlanStore::copies(key);
    QCOMPARE(copies.size(), 2);
    QCOMPARE(copies.first().path, second);
    QCOMPARE(copies.first().rule, static_cast<int>(CutRule::KeepRangesMinusRemoved));
    StoredPlan stillMarked;
    QVERIFY(PlanStore::load(key, &stillMarked));
    QCOMPARE(stillMarked.removed, QSet<int>({ 3 }));

    // Saving the same file again updates its row instead of listing it twice.
    SavedCopy again = older;
    again.savedAt = 300;
    QVERIFY(PlanStore::addCopy(key, again));
    QCOMPARE(PlanStore::copies(key).size(), 2);
    QCOMPARE(PlanStore::copies(key).first().path, first);

    // A copy that is no longer there is not offered.
    QVERIFY(QFile::remove(first));
    const QList<SavedCopy> remaining = PlanStore::copies(key);
    QCOMPARE(remaining.size(), 1);
    QCOMPARE(remaining.first().path, second);

    PlanStore::clearDirectoryOverride();
}

void PageEditTest::planStorePrunesPlansOfMissingFiles()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    PlanStore::setDirectoryForTesting(directory.path());

    const QString comic = directory.filePath(QStringLiteral("book.cbz"));
    QVERIFY(writeComic(comic, 9));

    PlanKey key;
    key.comicPath = comic;
    StoredPlan plan;
    plan.removed.insert(1);
    QVERIFY(PlanStore::save(key, plan));
    QCOMPARE(QDir(PlanStore::directory()).entryList({ QStringLiteral("*.json") }, QDir::Files).size(), 1);

    // The comic is gone: the plan has nobody left to apply it to.
    QVERIFY(QFile::remove(comic));
    PlanStore::pruneMissing();
    QVERIFY(QDir(PlanStore::directory()).entryList({ QStringLiteral("*.json") }, QDir::Files).isEmpty());

    PlanStore::clearDirectoryOverride();
}

void PageEditTest::planStoreUsesTheLibraryDatabase()
{
    QTemporaryDir library;
    QTemporaryDir settings;
    QVERIFY(library.isValid());
    QVERIFY(settings.isValid());
    PlanStore::setDirectoryForTesting(settings.path());

    QVERIFY(QDir().mkpath(YACReader::LibraryPaths::libraryDataPath(library.path())));
    const QString databasePath = YACReader::LibraryPaths::libraryDatabasePath(library.path());
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("plan-store-test"));
        db.setDatabaseName(databasePath);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE comic_info (id INTEGER PRIMARY KEY)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO comic_info (id) VALUES (42)")));
        QVERIFY(DataBaseManagement::createCutPlanTables(db));
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("plan-store-test"));

    const QString comic = library.filePath(QStringLiteral("book.cbz"));
    QVERIFY(writeComic(comic, 9));
    const QString copy = library.filePath(QStringLiteral("book-edit-1.cbz"));
    QVERIFY(writeComic(copy, 4));

    PlanKey key;
    key.comicPath = comic;
    key.libraryRoot = library.path();
    key.comicInfoId = 42;

    StoredPlan plan;
    Range range;
    range.first = 0;
    range.last = 3;
    plan.ranges.append(range);
    plan.removed.insert(6);
    plan.lastRule = static_cast<int>(CutRule::KeepRanges);
    QVERIFY(PlanStore::save(key, plan));

    StoredPlan loaded;
    QVERIFY(PlanStore::load(key, &loaded));
    QCOMPARE(loaded.ranges.size(), 1);
    QCOMPARE(loaded.removed, QSet<int>({ 6 }));
    QCOMPARE(loaded.lastRule, static_cast<int>(CutRule::KeepRanges));

    // Nothing was left in the settings folder: the database is the place of record.
    QCOMPARE(QDir(settings.path()).entryList({ QStringLiteral("*.json") }, QDir::Files).size(), 0);

    SavedCopy savedCopy;
    savedCopy.path = copy;
    savedCopy.rule = static_cast<int>(CutRule::KeepRanges);
    savedCopy.keptPages = 4;
    savedCopy.sourcePages = 9;
    savedCopy.savedAt = 500;
    QVERIFY(PlanStore::addCopy(key, savedCopy));
    QCOMPARE(PlanStore::copies(key).size(), 1);

    // The rows follow the comic_info: deleting it takes the plan and the copies.
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("plan-store-check"));
        db.setDatabaseName(databasePath);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("PRAGMA foreign_keys = ON")));
        QVERIFY(query.exec(QStringLiteral("DELETE FROM comic_info WHERE id = 42")));
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM cut_plan")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 0);
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM cut_copy")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 0);
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("plan-store-check"));

    PlanStore::clearDirectoryOverride();
}

void PageEditTest::planStoreKeepsACopyOnlyTheFileKnows()
{
    QTemporaryDir library;
    QTemporaryDir settings;
    QVERIFY(library.isValid());
    QVERIFY(settings.isValid());
    PlanStore::setDirectoryForTesting(settings.path());

    QVERIFY(QDir().mkpath(YACReader::LibraryPaths::libraryDataPath(library.path())));
    const QString databasePath = YACReader::LibraryPaths::libraryDatabasePath(library.path());
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("plan-store-rescue"));
        db.setDatabaseName(databasePath);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE comic_info (id INTEGER PRIMARY KEY)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO comic_info (id) VALUES (42)")));
        QVERIFY(DataBaseManagement::createCutPlanTables(db));
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("plan-store-rescue"));

    const QString comic = library.filePath(QStringLiteral("book.cbz"));
    QVERIFY(writeComic(comic, 9));
    const QString copyPath = library.filePath(QStringLiteral("book-edit-1.cbz"));
    QVERIFY(writeComic(copyPath, 4));

    // A copy saved while the database could not take it exists in the settings file alone.
    PlanKey fileKey;
    fileKey.comicPath = comic;
    SavedCopy copy;
    copy.path = copyPath;
    copy.rule = static_cast<int>(CutRule::RemoveOnly);
    copy.keptPages = 4;
    copy.sourcePages = 9;
    copy.savedAt = 100;
    QVERIFY(PlanStore::addCopy(fileKey, copy));
    const QString file = QDir(PlanStore::directory()).filePath(PlanStore::keyFor(comic) + QStringLiteral(".json"));
    QVERIFY(QFile::exists(file));

    // The next save of the marks with the database available moves the record in. It must not
    // delete the file while the copy is only there: the marks and the copy both survive.
    PlanKey key;
    key.comicPath = comic;
    key.libraryRoot = library.path();
    key.comicInfoId = 42;
    StoredPlan plan;
    plan.removed.insert(2);
    QVERIFY(PlanStore::save(key, plan));
    QCOMPARE(PlanStore::copies(key).size(), 1);
    QCOMPARE(PlanStore::copies(key).first().path, copyPath);
    QVERIFY(!QFile::exists(file));

    // Dropping the marks keeps the copies too, as the header promises.
    PlanStore::clearMarks(key);
    QCOMPARE(PlanStore::copies(key).size(), 1);

    PlanStore::clearDirectoryOverride();
}

void PageEditTest::pairAlignmentSkipsThePagesTheCopyLacks()
{
    // A copy of pages 1, 2, 5 and 6: pages 3 and 4 form one missing run, and every
    // step of it knows the whole run, not only its own page.
    const QStringList left = { "p1.jpg", "p2.jpg", "p3.jpg", "p4.jpg", "p5.jpg", "p6.jpg" };
    const QStringList right = { "p1.jpg", "p2.jpg", "p5.jpg", "p6.jpg" };
    const PairAlignment alignment = PairAlignment::align(left, right);

    QCOMPARE(alignment.stepCount(), 6);
    QCOMPARE(alignment.pairedSteps(), 4);
    QCOMPARE(alignment.matchedPercent(), 66);

    QCOMPARE(alignment.step(0).left, 0);
    QCOMPARE(alignment.step(0).right, 0);
    QCOMPARE(alignment.step(0).missingCount, 0);
    QCOMPARE(alignment.step(1).right, 1);

    for (const int step : { 2, 3 }) {
        QCOMPARE(alignment.step(step).right, -1);
        QCOMPARE(alignment.step(step).missingCount, 2);
        QCOMPARE(alignment.step(step).missingFirst, 2);
        QCOMPARE(alignment.step(step).missingLast, 3);
    }
    QCOMPARE(alignment.step(2).left, 2);
    QCOMPARE(alignment.step(3).left, 3);

    QCOMPARE(alignment.step(4).left, 4);
    QCOMPARE(alignment.step(4).right, 2);
    QCOMPARE(alignment.step(5).right, 3);

    // Both rails find the step of the page they point at.
    QCOMPARE(alignment.stepForLeftPage(3), 3);
    QCOMPARE(alignment.stepForRightPage(2), 4);
    QCOMPARE(alignment.stepForLeftPage(9), -1);
}

void PageEditTest::pairAlignmentReportsAPageTheCopyOnlyHas()
{
    const QStringList left = { "p1.jpg", "p3.jpg" };
    const QStringList right = { "p1.jpg", "p2.jpg", "p3.jpg" };
    const PairAlignment alignment = PairAlignment::align(left, right);

    QCOMPARE(alignment.stepCount(), 3);
    QCOMPARE(alignment.step(1).left, -1);
    QCOMPARE(alignment.step(1).right, 1);
    QCOMPARE(alignment.step(1).extraCount, 1);
    QCOMPARE(alignment.step(1).extraFirst, 1);
    QCOMPARE(alignment.matchedPercent(), 100);
}

void PageEditTest::pairAlignmentResynchronisesAfterARenamedPage()
{
    // Page 2 was renamed in the copy: the walk reports it as one missing page and
    // one extra page, and pages 3 and 4 still pair with their copy.
    const QStringList left = { "p1.jpg", "p2.jpg", "p3.jpg", "p4.jpg" };
    const QStringList right = { "p1.jpg", "renamed.jpg", "p3.jpg", "p4.jpg" };
    const PairAlignment alignment = PairAlignment::align(left, right);

    QCOMPARE(alignment.pairedSteps(), 3);
    QCOMPARE(alignment.stepCount(), 5);
    QCOMPARE(alignment.step(1).left, 1);
    QCOMPARE(alignment.step(1).right, -1);
    QCOMPARE(alignment.step(2).left, -1);
    QCOMPARE(alignment.step(2).right, 1);
    QCOMPARE(alignment.step(3).left, 2);
    QCOMPARE(alignment.step(3).right, 2);
}

void PageEditTest::pairAlignmentOnUnrelatedBooksPairsNothing()
{
    // Another book: nothing lines up, and the window can say so instead of
    // pretending the walk means something.
    const QStringList left = { "a1.jpg", "a2.jpg", "a3.jpg", "a4.jpg" };
    const QStringList right = { "b1.jpg", "b2.jpg", "b3.jpg" };
    const PairAlignment alignment = PairAlignment::align(left, right);

    QCOMPARE(alignment.pairedSteps(), 0);
    QCOMPARE(alignment.matchedPercent(), 0);
    QCOMPARE(alignment.stepCount(), 7);
    for (int step = 0; step < 4; ++step) {
        QCOMPARE(alignment.step(step).left, step);
        QCOMPARE(alignment.step(step).right, -1);
    }
    for (int step = 4; step < 7; ++step) {
        QCOMPARE(alignment.step(step).left, -1);
    }

    // An empty copy leaves one run holding every page of the original.
    const PairAlignment empty = PairAlignment::align(left, { });
    QCOMPARE(empty.stepCount(), 4);
    QCOMPARE(empty.pairedSteps(), 0);
    QCOMPARE(empty.step(0).missingCount, 4);
    QCOMPARE(empty.matchedPercent(), 0);
}

void PageEditTest::pairVerifierCountsTheDifferencesAndTheMissingPages()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString left = dir.filePath(QStringLiteral("left.cbz"));
    const QString right = dir.filePath(QStringLiteral("right.cbz"));
    QVERIFY(writeComic(left, 4));

    // The copy has pages 1, 2 and 4: page 3 is missing, and page 2 is not the
    // same bytes. The pairs the alignment would produce are given directly.
    YACReader::ZipWriter writer;
    QVERIFY(writer.open(right));
    QVERIFY(writer.addFile(QStringLiteral("p1.jpg"), "page-1"));
    QVERIFY(writer.addFile(QStringLiteral("p2.jpg"), "other"));
    QVERIFY(writer.addFile(QStringLiteral("p4.jpg"), "page-4"));
    QVERIFY(writer.close());

    const QVector<PairVerifyEntry> pairs { { 0, 0, 0 }, { 1, 1, 1 }, { 3, 3, 2 } };
    int lastDone = -1;
    const PairVerifyResult result = verifyPairContent(left, right, pairs, nullptr,
                                                      [&lastDone](int done, int) { lastDone = done; });
    QCOMPARE(result.error, QString());
    QVERIFY(!result.cancelled);
    QCOMPARE(result.identical, 2);
    QCOMPARE(result.different, 1);
    QCOMPARE(result.firstDifferentStep, 1);
    QCOMPARE(lastDone, 3);

    // A token that is already set stops the walk before the first pair.
    std::atomic_bool cancelled(true);
    const PairVerifyResult stopped = verifyPairContent(left, right, pairs, &cancelled);
    QVERIFY(stopped.cancelled);
    QCOMPARE(stopped.identical, 0);
    QCOMPARE(stopped.different, 0);
}

void PageEditTest::markBadgeSitsWhereTheReaderPutIt()
{
    // page-edit: the badge is a floating widget of the reader, so its geometry is
    // taken against the viewport, not against a page.
    const QRectF window(0, 0, 1000, 800);
    const QRectF circle = markBadgeCircleIn(window, QPointF(500, 400), 200);

    // The badge takes the diameter it was given and sits where the reader put it.
    QCOMPARE(circle.size(), QSizeF(200, 200));
    QCOMPARE(circle.center(), QPointF(500, 400));

    // The resize handle lives on the lower-right edge of the disc, where a
    // pointer naturally looks for a corner.
    const MarkBadge badge = markBadgeForCircle(circle);
    QVERIFY(badge.handle.width() >= 9.0);
    QVERIFY(badge.handle.center().x() > badge.circle.center().x());
    QVERIFY(badge.handle.center().y() > badge.circle.center().y());

    // Dragging the handle is a distance from the centre over the page's shorter
    // side, so a pointer past the edge still asks for the largest badge.
    const qreal pageShortSide = 400.0;
    QCOMPARE(markBadgeScaleFor(pageShortSide, circle.center(), circle.center() + QPointF(0, 100)), 0.5);
    QCOMPARE(markBadgeScaleFor(pageShortSide, circle.center(), circle.center() + QPointF(0, 160)), 0.8);
    QCOMPARE(markBadgeScaleFor(pageShortSide, circle.center(), circle.center() + QPointF(0, 1000)), MaxMarkScale);
    QCOMPARE(markBadgeScaleFor(pageShortSide, circle.center(), circle.center()), MinMarkScale);
}

void PageEditTest::markBadgeStaysInsideTheWindow()
{
    const QRectF window(0, 0, 1000, 800);

    // A badge parked at the top-left corner and made large is pulled back until
    // it fits; it never leaves the reader's viewport.
    const QRectF corner = markBadgeCircleIn(window, QPointF(-100, -100), 300);
    QVERIFY(corner.left() >= window.left());
    QVERIFY(corner.top() >= window.top());
    QVERIFY(corner.right() <= window.right());
    QVERIFY(corner.bottom() <= window.bottom());

    // The smallest badge is still wide enough to hit with a pointer.
    const QRectF small = markBadgeCircleIn(window, QPointF(0, 0), 400.0 * MinMarkScale);
    QCOMPARE(small.width(), 400.0 * MinMarkScale);
    const MarkBadge smallBadge = markBadgeForCircle(small);
    QVERIFY(smallBadge.handle.width() >= 9.0);

    // The pointer position is turned back into a clamped centre, which is what
    // the drag stores.
    const QPointF centre = markBadgeCenterFor(window, QPointF(-100, -100), 200);
    QCOMPARE(centre, QPointF(100, 100));
    const QPointF far = markBadgeCenterFor(window, QPointF(9999, 9999), 200);
    QCOMPARE(far, QPointF(900, 700));

    QCOMPARE(clampMarkScale(1.8), MaxMarkScale);
    QCOMPARE(clampMarkScale(0.0), MinMarkScale);
}

void PageEditTest::sourceKindTellsWhatCanBeWritten()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString cbz = dir.filePath(QStringLiteral("a.cbz"));
    const QString zip = dir.filePath(QStringLiteral("a.ZIP"));
    const QString pdf = dir.filePath(QStringLiteral("a.pdf"));
    const QString epub = dir.filePath(QStringLiteral("a.epub"));
    const QString cbr = dir.filePath(QStringLiteral("a.cbr"));
    const QString rar = dir.filePath(QStringLiteral("a.rar"));
    const QString cb7 = dir.filePath(QStringLiteral("a.cb7"));
    const QString tar = dir.filePath(QStringLiteral("a.cbt"));
    const QString other = dir.filePath(QStringLiteral("a.docx"));
    for (const QString &path : { cbz, zip, pdf, epub, cbr, rar, cb7, tar, other }) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("x");
    }
    const QString folder = dir.filePath(QStringLiteral("folder"));
    QVERIFY(QDir().mkpath(folder));

    QCOMPARE(sourceKindFor(cbz), SourceKind::Zip);
    QCOMPARE(sourceKindFor(zip), SourceKind::Zip);
    QCOMPARE(sourceKindFor(pdf), SourceKind::Pdf);
    QCOMPARE(sourceKindFor(epub), SourceKind::Epub);
    QCOMPARE(sourceKindFor(cbr), SourceKind::OtherArchive);
    QCOMPARE(sourceKindFor(rar), SourceKind::OtherArchive);
    QCOMPARE(sourceKindFor(cb7), SourceKind::OtherArchive);
    QCOMPARE(sourceKindFor(tar), SourceKind::OtherArchive);
    QCOMPARE(sourceKindFor(other), SourceKind::Other);
    QCOMPARE(sourceKindFor(folder), SourceKind::Folder);
    QCOMPARE(sourceKindFor(dir.filePath(QStringLiteral("gone.cbz"))), SourceKind::Missing);

    QVERIFY(sourceKindIsWritable(SourceKind::Zip));
    QVERIFY(sourceKindIsWritable(SourceKind::OtherArchive));
    for (const SourceKind kind : { SourceKind::Folder, SourceKind::Pdf, SourceKind::Epub, SourceKind::Other, SourceKind::Missing }) {
        QVERIFY(!sourceKindIsWritable(kind));
    }

    // A zip book keeps its extension; every other archive leaves as a .cbz,
    // because a comic is what it is and a bare .zip looks like a container.
    QCOMPARE(outputSuffixFor(cbz), QStringLiteral("cbz"));
    QCOMPARE(outputSuffixFor(zip), QStringLiteral("zip"));
    QCOMPARE(outputSuffixFor(cbr), QStringLiteral("cbz"));
    QCOMPARE(outputSuffixFor(rar), QStringLiteral("cbz"));
    QCOMPARE(outputSuffixFor(cb7), QStringLiteral("cbz"));
    QCOMPARE(outputSuffixFor(pdf), QString());
    QCOMPARE(outputSuffixFor(folder), QString());

    // The writer refuses the same files the dialog does, not a copy of the rule.
    WriteRequest request;
    request.sourcePath = folder;
    request.outputPath = dir.filePath(QStringLiteral("folder-edit-1"));
    request.keepPages.append(0);
    QCOMPARE(writeEditedCopy(request).result, WriteResult::UnsupportedSource);

    request.sourcePath = pdf;
    request.outputPath = dir.filePath(QStringLiteral("a-edit-1.pdf"));
    QCOMPARE(writeEditedCopy(request).result, WriteResult::UnsupportedSource);
    QVERIFY(!QFileInfo::exists(request.outputPath));
}

void PageEditTest::writerStopsWhenCancelled()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("book.cbz"));
    const QString output = dir.filePath(QStringLiteral("book-edit-1.cbz"));
    QVERIFY(writeComic(source, 30));

    auto cancelled = std::make_shared<std::atomic_bool>(true);
    WriteRequest request;
    request.sourcePath = source;
    request.outputPath = output;
    for (int page = 0; page < 30; ++page) {
        request.keepPages.append(page);
    }
    request.cancelled = cancelled;

    const WriteOutcome outcome = writeEditedCopy(request);
    QCOMPARE(outcome.result, WriteResult::Cancelled);
    QVERIFY(!QFileInfo::exists(output));
    QVERIFY(!QFileInfo::exists(output + QStringLiteral(".part")));

    // Nothing was cancelled: the same request writes the book.
    request.cancelled = std::make_shared<std::atomic_bool>(false);
    const WriteOutcome written = writeEditedCopy(request);
    QVERIFY(written.ok());
    QVERIFY(QFileInfo::exists(output));
}

void PageEditTest::slicedWriterComposesTheBandsItIsGiven()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("book.cbz"));
    const QString output = dir.filePath(QStringLiteral("book-slices.cbz"));
    QVERIFY(writeBandedComic(source));

    SliceUnit whole;
    whole.bands.append(Band { 0, 0, 120 });

    SliceUnit top;
    top.bands.append(Band { 0, 0, 40 });

    // A page joined from the top and the bottom of the same source page, in
    // reading order: the writer stacks them and leaves the blue middle out.
    SliceUnit joined;
    joined.bands.append(Band { 0, 0, 20 });
    joined.bands.append(Band { 0, 80, 120 });

    // A page turned a quarter clockwise keeps the orientation the reader saw.
    SliceUnit turned;
    turned.bands.append(Band { 0, 0, 120 });
    turned.transform = 1;

    SliceWriteRequest request;
    request.sourcePath = source;
    request.outputPath = output;
    request.units = { whole, top, joined, turned };

    int lastDone = 0;
    request.progress = [&lastDone](int done, int) { lastDone = done; };
    const WriteOutcome outcome = writeSlicedCopy(request);
    QVERIFY2(outcome.ok(), qPrintable(outcome.detail));
    QCOMPARE(outcome.writtenPages, 4);
    QCOMPARE(lastDone, 4);
    QVERIFY(!QFileInfo::exists(output + QStringLiteral(".part")));

    CompressedArchive copy(output);
    QVERIFY(copy.isValid());
    QCOMPARE(copy.getFileNames(), QList<QString>({ QStringLiteral("p0001.png"), QStringLiteral("p0002.png"), QStringLiteral("p0003.png"), QStringLiteral("p0004.png") }));

    const auto imageAt = [&copy](int index) {
        QImage image;
        image.loadFromData(copy.getRawDataAtIndex(index));
        return image;
    };

    const QImage first = imageAt(0);
    QCOMPARE(first.size(), QSize(40, 120));
    QCOMPARE(first.pixelColor(20, 20), QColor(220, 30, 30));
    QCOMPARE(first.pixelColor(20, 100), QColor(30, 200, 30));

    const QImage second = imageAt(1);
    QCOMPARE(second.size(), QSize(40, 40));
    QCOMPARE(second.pixelColor(20, 20), QColor(220, 30, 30));

    const QImage third = imageAt(2);
    QCOMPARE(third.size(), QSize(40, 60));
    QCOMPARE(third.pixelColor(20, 10), QColor(220, 30, 30));
    QCOMPARE(third.pixelColor(20, 50), QColor(30, 200, 30));

    // The turned page keeps the orientation the reader saw: a quarter clockwise
    // swaps its sides, and the top of the drawing is now on the right.
    const QImage fourth = imageAt(3);
    QCOMPARE(fourth.size(), QSize(120, 40));
    QCOMPARE(fourth.pixelColor(110, 20), QColor(220, 30, 30));
    QCOMPARE(fourth.pixelColor(10, 20), QColor(30, 200, 30));
}

void PageEditTest::aFailedSlicedWriteLeavesNoPartBehind()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("book.cbz"));
    const QString output = dir.filePath(QStringLiteral("book-failed.cbz"));
    QVERIFY(writeBandedComic(source));

    // A unit that names a page the archive does not have fails while the archive
    // is still open. The temporary file has to be gone once it returns.
    SliceUnit bad;
    bad.bands.append(Band { 9, 0, 10 });

    SliceWriteRequest request;
    request.sourcePath = source;
    request.outputPath = output;
    request.units = { bad };

    const WriteOutcome outcome = writeSlicedCopy(request);
    QVERIFY(!outcome.ok());
    QCOMPARE(outcome.result, WriteResult::PageUnreadable);
    QVERIFY(!QFileInfo::exists(output + QStringLiteral(".part")));
    QVERIFY(!QFileInfo::exists(output));
}

// A read-back that fails must remove the temporary too. The archive used for
// the check holds the file open until it is destroyed, so the removal has to
// run after that scope on Windows (S11).
void PageEditTest::aFailedSlicedVerificationLeavesNoPartBehind()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("book.cbz"));
    const QString output = dir.filePath(QStringLiteral("book-bad-check.cbz"));
    QVERIFY(writeBandedComic(source));

    SliceUnit whole;
    whole.bands.append(Band { 0, 0, 120 });

    SliceWriteRequest request;
    request.sourcePath = source;
    request.outputPath = output;
    request.units = { whole };
    request.beforeVerify = [](const QString &temporary) {
        QFile file(temporary);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("this is not a zip");
    };

    const WriteOutcome outcome = writeSlicedCopy(request);
    QCOMPARE(outcome.result, WriteResult::VerifyFailed);
    QVERIFY(!QFileInfo::exists(output + QStringLiteral(".part")));
    QVERIFY(!QFileInfo::exists(output));
}

void PageEditTest::aFailedPlainVerificationLeavesNoPartBehind()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("book.cbz"));
    const QString output = dir.filePath(QStringLiteral("book-bad-check.cbz"));
    QVERIFY(writeComic(source, 2));

    WriteRequest request;
    request.sourcePath = source;
    request.outputPath = output;
    request.keepPages = { 0, 1 };
    request.beforeVerify = [](const QString &temporary) {
        QFile file(temporary);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("this is not a zip");
    };

    const WriteOutcome outcome = writeEditedCopy(request);
    QCOMPARE(outcome.result, WriteResult::VerifyFailed);
    QVERIFY(!QFileInfo::exists(output + QStringLiteral(".part")));
    QVERIFY(!QFileInfo::exists(output));
}

void PageEditTest::aCancelDuringVerificationLeavesNoPartBehind()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("book.cbz"));
    const QString output = dir.filePath(QStringLiteral("book-cancelled-check.cbz"));
    QVERIFY(writeComic(source, 3));

    auto cancelled = std::make_shared<std::atomic_bool>(false);
    WriteRequest request;
    request.sourcePath = source;
    request.outputPath = output;
    request.keepPages = { 0, 1, 2 };
    request.cancelled = cancelled;
    request.beforeVerify = [cancelled](const QString &) { cancelled->store(true); };

    const WriteOutcome outcome = writeEditedCopy(request);
    QCOMPARE(outcome.result, WriteResult::Cancelled);
    QVERIFY(!QFileInfo::exists(output + QStringLiteral(".part")));
    QVERIFY(!QFileInfo::exists(output));
}

int main(int argc, char *argv[])
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication app(argc, argv);
    PageEditTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "main.moc"
