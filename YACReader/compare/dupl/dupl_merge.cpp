#include "dupl_merge.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>

#include <algorithm>
#include <cstring>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

bool startsWith(const QByteArray &bytes, const char *magic, int size)
{
    return bytes.size() >= size && std::memcmp(bytes.constData(), magic, size_t(size)) == 0;
}

// The `ftyp` box of an AVIF or an AVIF sequence: bytes 4–7 name the box, 8–11 the brand.
bool isAvif(const QByteArray &bytes)
{
    if (bytes.size() < 12 || !startsWith(bytes.mid(4), "ftyp", 4))
        return false;

    const QByteArray brand = bytes.mid(8, 4);
    return brand == "avif" || brand == "avis";
}

}

namespace {

QVector<PageRef> mergedPageOrderFor(const Session &session, Book leftBook, ExportContent content, bool useGroups)
{
    QVector<PageRef> order;

    const Book rightBook = leftBook == Book::A ? Book::B : Book::A;

    const QVector<QVector<PageRef>> groups = useGroups ? session.groupPages(true)
                                                       : QVector<QVector<PageRef>>();
    QHash<PageRef, int> groupOfPage;
    for (int index = 0; index < groups.size(); ++index) {
        for (const PageRef &page : groups.at(index))
            groupOfPage.insert(page, index);
    }

    // The anchor of a group: the pair the greedy pass locked, which is the one the user saw as
    // the pair of that group. A group whose pairs were all unlocked uses its closest pair,
    // which is the first row of the group because the rows are sorted closest first.
    struct Anchor {
        int pageA = -1;
        int pageB = -1;
    };
    QVector<Anchor> anchors(groups.size());
    QVector<bool> anchored(groups.size(), false);
    for (const MatchRow &row : session.rows()) {
        if (!row.locked)
            continue;
        const int index = row.group - 1;
        if (index < 0 || index >= anchors.size() || anchored.at(index))
            continue;
        anchors[index] = { row.pageA, row.pageB };
        anchored[index] = true;
    }
    for (const MatchRow &row : session.rows()) {
        const int index = row.group - 1;
        if (index < 0 || index >= anchors.size() || anchored.at(index))
            continue;
        anchors[index] = { row.pageA, row.pageB };
        anchored[index] = true;
    }

    // One group, as the merge writes it: sorted around the anchor, the left book first when
    // two pages sit at the same distance from it.
    QVector<QVector<PageRef>> ordered(groups.size());
    for (int index = 0; index < groups.size(); ++index) {
        QVector<PageRef> members = groups.at(index);
        const Anchor anchor = anchored.at(index) ? anchors.at(index) : Anchor { };
        std::sort(members.begin(), members.end(), [leftBook, anchor](const PageRef &first, const PageRef &second) {
            const auto offset = [&anchor](const PageRef &page) {
                const int anchorPage = page.book == Book::A ? anchor.pageA : anchor.pageB;
                return anchorPage < 0 ? page.page : page.page - anchorPage;
            };

            const int firstOffset = offset(first);
            const int secondOffset = offset(second);
            if (firstOffset != secondOffset)
                return firstOffset < secondOffset;
            if (first.book != second.book)
                return first.book == leftBook;
            return first.page < second.page;
        });
        ordered[index] = members;
    }

    const auto keep = [&session, &order, content](const PageRef &page) {
        if (session.isDeleted(page))
            return;
        if (content == ExportContent::SavedOnly && !session.isSaved(page))
            return;
        order.append(page);
    };

    QVector<bool> placed(groups.size(), false);
    for (Book book : { leftBook, rightBook }) {
        const int pages = session.pageCount(book);
        for (int page = 0; page < pages; ++page) {
            const PageRef ref { book, page };
            const auto found = groupOfPage.constFind(ref);
            if (found == groupOfPage.constEnd()) {
                // A page no pair names keeps the place the book gives it.
                keep(ref);
                continue;
            }

            const int group = *found;
            if (placed.at(group))
                continue;
            placed[group] = true;
            // The group is placed where its first page is read, as one block: the two versions
            // of the same page end up next to each other, not three hundred pages apart.
            for (const PageRef &member : ordered.at(group))
                keep(member);
        }
    }

    return order;
}

}

QVector<PageRef> mergedPageOrder(const Session &session, Book leftBook)
{
    return mergedPageOrderFor(session, leftBook, ExportContent::NotDeleted, true);
}

QVector<PageRef> selectedBookPages(const Session &session, Book book, ExportContent content)
{
    QVector<PageRef> pages;
    const int count = session.pageCount(book);
    for (int page = 0; page < count; ++page) {
        const PageRef ref { book, page };
        if (session.isDeleted(ref))
            continue;
        if (content == ExportContent::SavedOnly && !session.isSaved(ref))
            continue;
        pages.append(ref);
    }
    return pages;
}

QVector<PageRef> defaultMergedPageOrder(const Session &session, Book leftBook)
{
    const Book rightBook = leftBook == Book::A ? Book::B : Book::A;
    const int leftPages = session.pageCount(leftBook);
    const int rightPages = session.pageCount(rightBook);
    const int count = std::max(leftPages, rightPages);

    QVector<PageRef> order;
    order.reserve(leftPages + rightPages);
    for (int page = 0; page < count; ++page) {
        if (page < leftPages)
            order.append({ leftBook, page });
        if (page < rightPages)
            order.append({ rightBook, page });
    }
    return order;
}

QVector<PageRef> ensuredMergedPageOrder(Session &session, Book leftBook)
{
    if (!session.hasExportOrder())
        session.resetExportOrder(leftBook);
    return session.exportOrder();
}

QVector<PageRef> exportedMergedPageOrder(const Session &session, Book leftBook, ExportContent content)
{
    // The export is independent of the analysis: only the explicit order of the preview (or
    // the default page-number interleave when there is none) decides the page sequence.
    const QVector<PageRef> order = session.hasExportOrder()
            ? session.exportOrder()
            : defaultMergedPageOrder(session, leftBook);

    QVector<PageRef> pages;
    pages.reserve(order.size());
    for (const PageRef &page : order) {
        if (session.isDeleted(page))
            continue;
        if (content == ExportContent::SavedOnly && !session.isSaved(page))
            continue;
        pages.append(page);
    }
    return pages;
}

QString mergedFilePath(const QString &pathA, const QString &pathB)
{
    return mergedFilePathIn(QFileInfo(pathA).absolutePath(), pathA, pathB);
}

QString mergedFilePathIn(const QString &directory, const QString &pathA, const QString &pathB)
{
    const QFileInfo first(pathA);
    const QFileInfo second(pathB);

    const QString name = first.completeBaseName() + QStringLiteral(" + ") + second.completeBaseName();

    QString candidate = QDir(directory).filePath(name + QStringLiteral(".cbz"));
    if (!QFileInfo::exists(candidate))
        return candidate;

    for (int number = 2;; ++number) {
        candidate = QDir(directory).filePath(
                QStringLiteral("%1 (%2).cbz").arg(name).arg(number));
        if (!QFileInfo::exists(candidate))
            return candidate;
    }
}

QString suffixOf(const QByteArray &bytes)
{
    if (startsWith(bytes, "\xFF\xD8", 2))
        return QStringLiteral(".jpg");
    if (startsWith(bytes, "\x89PNG\r\n\x1A\n", 8))
        return QStringLiteral(".png");
    if (bytes.size() >= 12 && startsWith(bytes, "RIFF", 4) && bytes.mid(8, 4) == "WEBP")
        return QStringLiteral(".webp");
    if (isAvif(bytes))
        return QStringLiteral(".avif");
    if (startsWith(bytes, "GIF87a", 6) || startsWith(bytes, "GIF89a", 6))
        return QStringLiteral(".gif");
    if (startsWith(bytes, "BM", 2))
        return QStringLiteral(".bmp");
    return QStringLiteral(".jpg");
}

}
}
}
