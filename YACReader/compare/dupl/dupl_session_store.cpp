#include "dupl_session_store.h"

#include "dupl_session.h"
#include "dupl_settings.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

constexpr int fileVersion = 1;

QJsonObject settingsToJson(const Settings &settings)
{
    QJsonObject object;
    object.insert(QStringLiteral("algorithm"), static_cast<int>(settings.algorithm));
    object.insert(QStringLiteral("thresholdSquaredSum"), settings.thresholdSquaredSum);
    object.insert(QStringLiteral("thresholdSsim"), settings.thresholdSsim);
    object.insert(QStringLiteral("reducedImageSize"), settings.reducedImageSize);
    object.insert(QStringLiteral("ignoreFrameWidth"), settings.ignoreFrameWidth);
    object.insert(QStringLiteral("minimalImageSize"), settings.minimalImageSize);
    object.insert(QStringLiteral("maximalImageSize"), settings.maximalImageSize);
    object.insert(QStringLiteral("ratioControl"), settings.ratioControl);
    object.insert(QStringLiteral("sizeControl"), settings.sizeControl);
    object.insert(QStringLiteral("typeControl"), settings.typeControl);
    object.insert(QStringLiteral("ratioResolution"), settings.ratioResolution);
    object.insert(QStringLiteral("shiftSearch"), settings.shiftSearch);
    object.insert(QStringLiteral("highlightEnabled"), settings.highlightEnabled);
    object.insert(QStringLiteral("highlightSensitivity"), settings.highlightSensitivity);
    object.insert(QStringLiteral("maxBoxes"), settings.maxBoxes);
    object.insert(QStringLiteral("penThickness"), settings.penThickness);
    object.insert(QStringLiteral("viewMode"), static_cast<int>(settings.viewMode));
    return object;
}

Settings settingsFromJson(const QJsonObject &object)
{
    // A missing or damaged value keeps AntiDupl's default: the file is a memory aid, not a
    // contract, and a hand-edited one must not decide how the comparer runs.
    Settings defaults;
    Settings settings;
    settings.algorithm = static_cast<Algorithm>(std::clamp(
            object.value(QStringLiteral("algorithm")).toInt(static_cast<int>(defaults.algorithm)), 0, 1));
    settings.thresholdSquaredSum = object.value(QStringLiteral("thresholdSquaredSum")).toInt(defaults.thresholdSquaredSum);
    settings.thresholdSsim = object.value(QStringLiteral("thresholdSsim")).toInt(defaults.thresholdSsim);
    settings.reducedImageSize = object.value(QStringLiteral("reducedImageSize")).toInt(defaults.reducedImageSize);
    settings.ignoreFrameWidth = object.value(QStringLiteral("ignoreFrameWidth")).toInt(defaults.ignoreFrameWidth);
    settings.minimalImageSize = object.value(QStringLiteral("minimalImageSize")).toInt(defaults.minimalImageSize);
    settings.maximalImageSize = object.value(QStringLiteral("maximalImageSize")).toInt(defaults.maximalImageSize);
    settings.ratioControl = object.value(QStringLiteral("ratioControl")).toBool(defaults.ratioControl);
    settings.sizeControl = object.value(QStringLiteral("sizeControl")).toBool(defaults.sizeControl);
    settings.typeControl = object.value(QStringLiteral("typeControl")).toBool(defaults.typeControl);
    settings.ratioResolution = object.value(QStringLiteral("ratioResolution")).toInt(defaults.ratioResolution);
    settings.shiftSearch = object.value(QStringLiteral("shiftSearch")).toBool(defaults.shiftSearch);
    settings.highlightEnabled = object.value(QStringLiteral("highlightEnabled")).toBool(defaults.highlightEnabled);
    settings.highlightSensitivity = object.value(QStringLiteral("highlightSensitivity")).toInt(defaults.highlightSensitivity);
    settings.maxBoxes = object.value(QStringLiteral("maxBoxes")).toInt(defaults.maxBoxes);
    settings.penThickness = object.value(QStringLiteral("penThickness")).toInt(defaults.penThickness);
    settings.viewMode = static_cast<ViewMode>(std::clamp(
            object.value(QStringLiteral("viewMode")).toInt(static_cast<int>(defaults.viewMode)), 0, 1));
    settings.clamp();
    return settings;
}

Book storedBookAsBook(int stored, bool flipped)
{
    // Stored: 0 is the first book of the file, 1 the second. Flipped: the file was written
    // with the other book on the left, so its first book is the caller's B.
    const bool first = stored == 0;
    return (first != flipped) ? Book::A : Book::B;
}

}

QString sessionBookKey(const QString &absolutePath)
{
    const QFileInfo info(absolutePath);
    // The folder is part of the identity: `book.cbz` in two folders can have the
    // same size, timestamp and name, and the two books are not the same session.
    const QString identity = QStringLiteral("%1|%2|%3|%4")
                                     .arg(info.size())
                                     .arg(info.lastModified().toMSecsSinceEpoch())
                                     .arg(info.absolutePath())
                                     .arg(info.fileName());
    return QString::fromLatin1(
            QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
}

QString sessionFilePath(const QString &directory, const QString &pathA, const QString &pathB)
{
    QString first = sessionBookKey(pathA);
    QString second = sessionBookKey(pathB);
    if (second < first)
        std::swap(first, second);
    return QDir(directory).filePath(QStringLiteral("%1-%2.json").arg(first, second));
}

bool saveSession(const Session &session, const QString &filePath)
{
    if (!session.hasBooks() || filePath.isEmpty())
        return false;

    QJsonObject root;
    root.insert(QStringLiteral("version"), fileVersion);

    QJsonArray books;
    for (Book book : { Book::A, Book::B }) {
        QJsonObject entry;
        entry.insert(QStringLiteral("path"), session.bookPath(book));
        entry.insert(QStringLiteral("pages"), session.pageCount(book));
        books.append(entry);
    }
    root.insert(QStringLiteral("books"), books);

    root.insert(QStringLiteral("settings"), settingsToJson(session.settings()));
    root.insert(QStringLiteral("skippedPages"), session.skippedPages());
    root.insert(QStringLiteral("analysed"), session.isAnalysed());
    root.insert(QStringLiteral("stale"), session.isStale());

    // The groups are not written: they are a function of the rows, and recomputing them on load
    // cannot drift from the pairs the way a stored copy can.
    QJsonArray rows;
    for (const MatchRow &row : session.rows()) {
        QJsonObject entry;
        entry.insert(QStringLiteral("a"), row.pageA);
        entry.insert(QStringLiteral("b"), row.pageB);
        entry.insert(QStringLiteral("difference"), row.difference);
        entry.insert(QStringLiteral("locked"), row.locked);
        rows.append(entry);
    }
    root.insert(QStringLiteral("rows"), rows);

    QJsonArray deleted;
    for (const PageRef &page : session.deleted()) {
        QJsonObject entry;
        entry.insert(QStringLiteral("book"), static_cast<int>(page.book));
        entry.insert(QStringLiteral("page"), page.page);
        deleted.append(entry);
    }
    root.insert(QStringLiteral("deleted"), deleted);

    QJsonArray mistakes;
    for (const QPair<int, int> &pair : session.mistakes()) {
        QJsonObject entry;
        entry.insert(QStringLiteral("a"), pair.first);
        entry.insert(QStringLiteral("b"), pair.second);
        mistakes.append(entry);
    }
    root.insert(QStringLiteral("mistakes"), mistakes);

    QJsonArray own;
    own.append(session.ownPage(Book::A));
    own.append(session.ownPage(Book::B));
    root.insert(QStringLiteral("own"), own);
    root.insert(QStringLiteral("browsing"), session.isBrowsing());
    root.insert(QStringLiteral("selectedRow"), session.selected());
    // Optional: a pair that was never merged has no file, and an older build ignores the key.
    root.insert(QStringLiteral("merged"), session.mergedFile());

    const QFileInfo info(filePath);
    QDir().mkpath(info.absolutePath());
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;

    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return file.error() == QFileDevice::NoError;
}

bool loadSession(Session &session, const QString &filePath)
{
    if (!session.hasBooks())
        return false;

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return false;

    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("version")).toInt() != fileVersion)
        return false;

    const QJsonArray books = root.value(QStringLiteral("books")).toArray();
    if (books.size() != 2)
        return false;

    const QString storedFirst = books.at(0).toObject().value(QStringLiteral("path")).toString();
    const QString storedSecond = books.at(1).toObject().value(QStringLiteral("path")).toString();
    if (!session.namesBook(storedFirst) || !session.namesBook(storedSecond))
        return false;

    // The file is a pair, not an order: the same two comics opened the other way round come
    // back turned around, with every page, mark and own page moved to its book.
    const bool flipped = session.bookOfPath(storedFirst) == Book::B;

    const Settings settings = settingsFromJson(root.value(QStringLiteral("settings")).toObject());

    QVector<Match> matches;
    for (const QJsonValue &value : root.value(QStringLiteral("rows")).toArray()) {
        const QJsonObject entry = value.toObject();
        const int first = entry.value(QStringLiteral("a")).toInt(-1);
        const int second = entry.value(QStringLiteral("b")).toInt(-1);
        const int pageA = flipped ? second : first;
        const int pageB = flipped ? first : second;
        if (pageA < 0 || pageB < 0 || pageA >= session.pageCount(Book::A) || pageB >= session.pageCount(Book::B))
            continue;

        Match match;
        match.leftPage = pageA;
        match.rightPage = pageB;
        match.difference = entry.value(QStringLiteral("difference")).toDouble();
        match.locked = entry.value(QStringLiteral("locked")).toBool(true);
        matches.append(match);
    }

    session.setRows(matches, settings, root.value(QStringLiteral("skippedPages")).toInt());
    if (!root.value(QStringLiteral("analysed")).toBool(true)) {
        // A pair stored before its run finished: the marks and the own page are worth keeping,
        // the empty pair list is not a result.
        session.clearRows();
    }

    QSet<PageRef> deleted;
    for (const QJsonValue &value : root.value(QStringLiteral("deleted")).toArray()) {
        const QJsonObject entry = value.toObject();
        const Book book = storedBookAsBook(entry.value(QStringLiteral("book")).toInt(), flipped);
        const int page = entry.value(QStringLiteral("page")).toInt(-1);
        if (page >= 0 && page < session.pageCount(book))
            deleted.insert({ book, page });
    }
    session.setDeletedPages(deleted);

    QSet<QPair<int, int>> mistakes;
    for (const QJsonValue &value : root.value(QStringLiteral("mistakes")).toArray()) {
        const QJsonObject entry = value.toObject();
        const int first = entry.value(QStringLiteral("a")).toInt(-1);
        const int second = entry.value(QStringLiteral("b")).toInt(-1);
        if (first < 0 || second < 0)
            continue;
        mistakes.insert(flipped ? qMakePair(second, first) : qMakePair(first, second));
    }
    session.setMistakes(mistakes);

    const QJsonArray own = root.value(QStringLiteral("own")).toArray();
    if (own.size() == 2) {
        const int first = own.at(0).toInt(0);
        const int second = own.at(1).toInt(0);
        session.setOwnPage(Book::A, flipped ? second : first);
        session.setOwnPage(Book::B, flipped ? first : second);
    }
    session.setBrowsing(root.value(QStringLiteral("browsing")).toBool(false));
    session.setSelectedRow(root.value(QStringLiteral("selectedRow")).toInt(-1));
    session.setMergedFile(root.value(QStringLiteral("merged")).toString());
    session.setStale(root.value(QStringLiteral("stale")).toBool(false));
    return true;
}

}
}
}
