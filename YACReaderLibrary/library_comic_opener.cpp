#include "library_comic_opener.h"

#include "comic_db.h"

#include <QtCore>

bool YACReader::openComic(const ComicDB &comic,
                          unsigned long long libraryId,
                          const QString &path,
                          OpenComicSource source)
{
    bool yacreaderFound = false;

    QStringList sourceParams;

    if (source.source == OpenComicSource::ReadingList) {
        sourceParams << QString("--readingListId=%1").arg(source.sourceId);
        if (source.entryId != 0)
            sourceParams << QString("--readingListEntryId=%1").arg(source.entryId);
    } else if (source.source == OpenComicSource::Unified) {
        // unified-library: the reader has to ask for the order of every library, not for
        // the folder of the comic
        sourceParams << QStringLiteral("--unifiedOrder");
    } else if (source.source == OpenComicSource::UnifiedSearch) {
        sourceParams << QStringLiteral("--unifiedSearchOrder");
    } else if (source.source == OpenComicSource::Trash) {
        sourceParams << QStringLiteral("--trashOrder");
    }

#ifdef Q_OS_MACOS
    QStringList possiblePaths { QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../../../") };
    possiblePaths += QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);

    for (auto &&ypath : possiblePaths) {
        QString yacreaderPath = QDir::cleanPath(ypath + "/YACReader.app");
        if (QFileInfo(yacreaderPath).exists()) {
            yacreaderFound = true;
            QStringList parameters { "-n", yacreaderPath, "--args", path, QString("--comicId=%1").arg(comic.file.id.value()), QString("--libraryId=%1").arg(libraryId) };
            parameters << sourceParams;
            QProcess::startDetached("open", parameters);
            break;
        }
    }
#endif

#ifdef Q_OS_WIN
    QString executablePath = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/YACReader.exe");
    QStringList parameters { path, QString("--comicId=%1").arg(comic.file.id.value()), QString("--libraryId=%1").arg(libraryId) };
    parameters << sourceParams;
    yacreaderFound = QProcess::startDetached(executablePath, parameters, QCoreApplication::applicationDirPath());
#endif

#if defined Q_OS_UNIX && !defined Q_OS_MACOS
    QStringList parameters { path, QString("--comicId=%1").arg(comic.file.id.value()), QString("--libraryId=%1").arg(libraryId) };
    parameters << sourceParams;
    yacreaderFound = QProcess::startDetached(QStringLiteral("YACReader"), parameters);
#endif

    return yacreaderFound;
}

QStringList YACReader::compareComicPairArguments(const ComicDB &left,
                                                 unsigned long long leftLibraryId,
                                                 const QString &leftRoot,
                                                 const ComicDB &right,
                                                 unsigned long long rightLibraryId,
                                                 const QString &rightRoot)
{
    const auto absolutePath = [](const QString &root, const ComicDB &comic) {
        return QDir::cleanPath(root + comic.file.path);
    };

    // compare: the left comic is described the way the reader has always been launched, and
    // the right one travels in its own arguments. The right root is handed over as well: the
    // library may be showing a folder, and the comic's own path is relative to the library
    // root, not to that folder.
    QStringList parameters { leftRoot,
                             QStringLiteral("--comicId=%1").arg(left.file.id.value()),
                             QStringLiteral("--libraryId=%1").arg(leftLibraryId),
                             QStringLiteral("--comparePath=%1").arg(absolutePath(rightRoot, right)),
                             QStringLiteral("--compareComicId=%1").arg(right.file.id.value()),
                             QStringLiteral("--compareLibraryId=%1").arg(rightLibraryId) };

    if (!rightRoot.isEmpty())
        parameters << QStringLiteral("--compareRoot=%1").arg(QDir::cleanPath(rightRoot));

    // compare-dupl: this comparison comes from the library, so the reader may run the duplicate
    // detection on its own. A comparison opened with `--comparePath` by anything else is not
    // touched by that setting.
    parameters << QStringLiteral("--compareFromLibrary");

    return parameters;
}

bool YACReader::openComicPair(const ComicDB &left,
                              unsigned long long leftLibraryId,
                              const QString &leftRoot,
                              const ComicDB &right,
                              unsigned long long rightLibraryId,
                              const QString &rightRoot)
{
    const QStringList parameters = compareComicPairArguments(left, leftLibraryId, leftRoot,
                                                             right, rightLibraryId, rightRoot);

    bool yacreaderFound = false;

#ifdef Q_OS_MACOS
    QStringList possiblePaths { QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../../../") };
    possiblePaths += QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);

    for (auto &&ypath : possiblePaths) {
        QString yacreaderPath = QDir::cleanPath(ypath + "/YACReader.app");
        if (QFileInfo(yacreaderPath).exists()) {
            yacreaderFound = true;
            QStringList macParameters { "-n", yacreaderPath, "--args" };
            macParameters << parameters;
            QProcess::startDetached("open", macParameters);
            break;
        }
    }
#endif

#ifdef Q_OS_WIN
    QString executablePath = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/YACReader.exe");
    yacreaderFound = QProcess::startDetached(executablePath, parameters, QCoreApplication::applicationDirPath());
#endif

#if defined Q_OS_UNIX && !defined Q_OS_MACOS
    yacreaderFound = QProcess::startDetached(QStringLiteral("YACReader"), parameters);
#endif

    return yacreaderFound;
}

namespace {

// Starts the reader with a prepared argument list, for the three platforms
// `openComicPair` handles. Kept in one place so the cut-pair launcher does not
// grow a fourth copy of the platform block.
bool startReader(const QStringList &parameters)
{
#ifdef Q_OS_MACOS
    QStringList possiblePaths { QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../../../") };
    possiblePaths += QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    for (auto &&ypath : possiblePaths) {
        const QString app = QDir::cleanPath(ypath + "/YACReader.app");
        if (QFileInfo(app).exists()) {
            QStringList macParameters { "-n", app, "--args" };
            macParameters << parameters;
            return QProcess::startDetached("open", macParameters);
        }
    }
    return false;
#elif defined(Q_OS_WIN)
    const QString executablePath = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/YACReader.exe");
    return QProcess::startDetached(executablePath, parameters, QCoreApplication::applicationDirPath());
#elif defined(Q_OS_UNIX)
    return QProcess::startDetached(QStringLiteral("YACReader"), parameters);
#else
    return false;
#endif
}

} // namespace

QStringList YACReader::cutComparePairArguments(const ComicDB &left, unsigned long long leftLibraryId,
                                               const QString &leftRoot, const QString &rightPath, int rightPage)
{
    // The positional argument is the library root, not the comic: the reader opens the original
    // by id from there. The pair window needs the file itself, so the original's absolute path
    // travels in an option of its own instead of being read from the first argument.
    const QString leftPath = QDir::cleanPath(leftRoot + (left.file.path.startsWith(QLatin1Char('/')) ? left.file.path : QLatin1String("/") + left.file.path));

    return QStringList { QDir::cleanPath(leftRoot),
                         QStringLiteral("--comicId=%1").arg(left.file.id.value()),
                         QStringLiteral("--libraryId=%1").arg(leftLibraryId),
                         QStringLiteral("--cutCompareLeftPath=%1").arg(QDir::fromNativeSeparators(leftPath)),
                         QStringLiteral("--cutComparePath=%1").arg(QDir::fromNativeSeparators(rightPath)),
                         QStringLiteral("--cutComparePage=%1").arg(qMax(0, rightPage)) };
}

bool YACReader::openCutComparePair(const ComicDB &left, unsigned long long leftLibraryId,
                                   const QString &leftRoot, const QString &rightPath, int rightPage)
{
    if (rightPath.isEmpty())
        return false;
    return startReader(cutComparePairArguments(left, leftLibraryId, leftRoot, rightPath, rightPage));
}

QStringList parseCommand(const QString &input)
{
    QRegularExpression regex(R"((?:\"([^\"]*)\")|(\S+))");
    QStringList result;
    auto it = regex.globalMatch(input);
    while (it.hasNext()) {
        QRegularExpressionMatch match = it.next();
        if (match.hasMatch()) {
            result << (match.captured(1).isEmpty() ? match.captured(2) : match.captured(1));
        }
    }
    return result;
}

bool YACReader::openComicInThirdPartyApp(const QString &command, const QString &path)
{
    QStringList parsed = parseCommand(command);
    if (parsed.isEmpty()) {
        qDebug() << "Empty command";
        return false;
    }

    QString program = parsed.takeFirst();
    QStringList rawArguments = parsed;
    QStringList arguments;

    auto placeholderFound = false;
    for (auto argument : rawArguments) {
        if (argument.contains("{comic_file_path}")) {
            placeholderFound = true;
            arguments << argument.replace("{comic_file_path}", path);
        } else {
            arguments << argument;
        }
    }

    if (!placeholderFound) {
        arguments << path;
    }

    return QProcess::startDetached(program, arguments);
}
