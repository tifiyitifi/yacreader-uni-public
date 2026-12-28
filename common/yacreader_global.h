#ifndef __YACREADER_GLOBAL_H
#define __YACREADER_GLOBAL_H

#include <QAbstractItemModel>
#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QMetaType>
#include <QStandardPaths>

class QLibrary;

// Compatibility for already released apps that still parse this file for update checks.
// TODO: remove after old releases have migrated away from scraping this header.
// #define VERSION "10.0.0"
#include "version.h"

// Used to check if the database needs to be updated, the version is stored in the database.
// This value is only incremented when the database structure changes.
#define DB_VERSION "10.10.8"

// history: how many rows one page of the reading history holds. The reader walks the first
// page, so this is also how many comics it can move through after one is opened from it.
static constexpr int HistoryPageRows = 1000;

#define IMPORT_COMIC_INFO_XML_METADATA "IMPORT_COMIC_INFO_XML_METADATA"
#define ORGANIZE_FILES_RELATIVE_TO_ROOT "ORGANIZE_FILES_RELATIVE_TO_ROOT"
#define ORGANIZE_FILES_FILENAME_PATTERN "ORGANIZE_FILES_FILENAME_PATTERN"
#define ORGANIZE_FILES_PATH_PATTERN "ORGANIZE_FILES_PATH_PATTERN"
#define ORGANIZE_FILES_SHOW_UNCHANGED "ORGANIZE_FILES_SHOW_UNCHANGED"
#define ORGANIZE_FILES_FILENAME_PRESETS "ORGANIZE_FILES_FILENAME_PRESETS"
#define ORGANIZE_FILES_PATH_PRESETS "ORGANIZE_FILES_PATH_PRESETS"
#define COMPARE_MODIFIED_DATE_ON_LIBRARY_UPDATES "COMPARE_MODIFIED_DATE_ON_LIBRARY_UPDATES"
#define UPDATE_LIBRARIES_AT_STARTUP "UPDATE_LIBRARIES_AT_STARTUP"
#define DETECT_CHANGES_IN_LIBRARIES_AUTOMATICALLY "DETECT_CHANGES_IN_LIBRARIES_AUTOMATICALLY"
#define UPDATE_LIBRARIES_PERIODICALLY "UPDATE_LIBRARIES_PERIODICALLY"
#define UPDATE_LIBRARIES_PERIODICALLY_INTERVAL "UPDATE_LIBRARIES_PERIODICALLY_INTERVAL"
#define UPDATE_LIBRARIES_AT_CERTAIN_TIME "UPDATE_LIBRARIES_AT_CERTAIN_TIME"
#define UPDATE_LIBRARIES_AT_CERTAIN_TIME_TIME "UPDATE_LIBRARIES_AT_CERTAIN_TIME_TIME"

#define NUM_DAYS_BETWEEN_VERSION_CHECKS "NUM_DAYS_BETWEEN_VERSION_CHECKS"
#define LAST_VERSION_CHECK "LAST_VERSION_CHECK"

// How a comic is deleted when it is not a permanent deletion. Shared by the library, the
// reader, and the headless server, whose settings live in YACReaderCommon.ini.
#define DELETE_POLICY "DELETE_POLICY"

// Random comic: the reader and the library both pick the next comic, so the mode and the
// three weights of reading state live in the common settings file as well.
#define RANDOM_COMIC_MODE "RANDOM_COMIC_MODE"
#define RANDOM_COMIC_UNREAD_WEIGHT "RANDOM_COMIC_UNREAD_WEIGHT"
#define RANDOM_COMIC_STARTED_WEIGHT "RANDOM_COMIC_STARTED_WEIGHT"
#define RANDOM_COMIC_READ_WEIGHT "RANDOM_COMIC_READ_WEIGHT"
#define RANDOM_COMIC_RECENT_ENABLED "RANDOM_COMIC_RECENT_ENABLED"
#define RANDOM_COMIC_RECENT_DAYS "RANDOM_COMIC_RECENT_DAYS"
#define RANDOM_COMIC_RECENT_MULTIPLIER "RANDOM_COMIC_RECENT_MULTIPLIER"
#define RANDOM_COMIC_HISTORY_LIMIT "RANDOM_COMIC_HISTORY_LIMIT"
#define RANDOM_COMIC_HISTORY_MIN_MULTIPLIER "RANDOM_COMIC_HISTORY_MIN_MULTIPLIER"

// fork identity: YACReader Uni is a separate product, so it uses its own application name (which
// moves the settings directory, the logs and the library list) and its own local-server name. Both
// let an official install keep running at the same time.
#define YACREADER_APP_NAME_SUFFIX "Uni"
// Official builds use ea343ff3-2005-4865-b212-7fa7c43999b8.
#define YACREADERLIBRARY_GUID "c7d1e4a2-8b35-4f60-9a17-3e5d2c9b8f41"

#define LIBRARIES "LIBRARIES"

#define DEFAULT_USER_AGENT "YACReader - Yet Another Comic Reader/" VERSION

#define MAX_LIBRARIES_WARNING_NUM 10

#ifdef Q_OS_MACOS
#define Y_MAC_UI
#endif

namespace YACReader {

enum YACReaderIPCMessages {
    RequestComicInfo = 0,
    SendComicInfo,
    // appended: a peer that does not know it never receives one
    DeleteComic,
    // a random comic of the order the reader is following, which only the library knows
    RequestRandomComic,
    // one page of the reading history: the reader has no library to read it from
    RequestHistory,
    // page-edit: the reader wrote a new file into a library folder and asks for
    // that folder to be scanned into the library
    RegisterComicFile,
    // locate-in-library: the reader asks the library window to show the comic in
    // its folder, select it and start the blue frame
    LocateComic,
};

enum YACReaderComicReadStatus {
    Unread = 0,
    Read = 1,
    Opened = 2
};

enum YACReaderErrors {
    SevenZNotFound = 700
};

enum LabelColors {
    YRed = 1,
    YOrange,
    YYellow,
    YGreen,
    YCyan,
    YBlue,
    YViolet,
    YPurple,
    YPink,
    YWhite,
    YLight,
    YDark
};

enum class FileType : int {
    Comic = 0,
    Manga,
    WesternManga,
    WebComic, // continuous vertical reading
    Yonkoma, // 4Koma
};

enum class DeletePolicy : int {
    // Move the file into `.yacreaderunilibrary/trash` and keep a `trash_comic` row, so it
    // can still be read, restored, or deleted for good later. This is the default.
    Trash = 0,
    // Move the file to the system recycle bin. The library keeps no record of it.
    RecycleBin,
};

struct DeletePreferences {
    DeletePolicy policy { DeletePolicy::Trash };
};

// One copy for every app: the Settings file is YACReaderCommon.ini.
DeletePreferences deletePreferences();
void saveDeletePreferences(const DeletePreferences &preferences);

// Random comic: weighted by reading state by default, with every weight positive so that a
// finished comic stays reachable; uniform ignores the weights completely.
enum class RandomComicMode : int {
    Weighted = 0,
    Uniform = 1
};

struct RandomComicPreferences {
    RandomComicMode mode { RandomComicMode::Weighted };
    double unreadWeight { 1.0 };
    double startedWeight { 0.25 };
    double readWeight { 0.02 };
    // Recently updated comics get this multiplier while their update time is inside the
    // window; older ones keep 1.0.
    bool recentUpdateEnabled { true };
    int recentUpdateDays { 3 };
    double recentUpdateMultiplier { 4.0 };
    // Randomly picked comics are remembered in a newest-first history of this many records;
    // the newest pick gets the minimum multiplier and older records move linearly to 1.0.
    int historyLimit { 1000 };
    double historyMinMultiplier { 0.10 };
};

RandomComicPreferences randomComicPreferences();
void saveRandomComicPreferences(const RandomComicPreferences &preferences);
// Writes only the fields that differ from `baseline`, so a library Save does
// not overwrite random settings another process changed while the dialog was open.
void saveRandomComicPreferences(const RandomComicPreferences &preferences,
                                const RandomComicPreferences &baseline);

enum class LibrariesUpdateInterval : int {
    Minutes30 = 0,
    Hourly,
    Hours2,
    Hours4,
    Hours8,
    Hours12,
    Daily,
};

struct OpenComicSource {
    enum Source {
        Folder = 0,
        ReadingList,
        // unified-library: the siblings are the unified order of every library
        Unified,
        // unified-library: the siblings are the last unified search results
        UnifiedSearch,
        // history: the siblings are the comics that were read, the most recent first
        History,
        // trash: the siblings are the comics waiting in the `trash` folder
        Trash
    };

    Source source;
    qulonglong sourceId;
    // the reading list entry that was opened, 0 if none; a reading list can have a comic more than once
    qulonglong entryId = 0;
    // history: the page the comic was opened from, as the offset of its first row, and whether
    // that page mixes every library. The reader walks the page it was shown, not the first one.
    // They are written after the comic in a request, not by the stream operator below: the
    // source sits in the middle of the message an older library parses, which would have taken
    // two more fields for the comic.
    int historyOffset = 0;
    bool historyEveryLibrary = false;
};

QDataStream &operator<<(QDataStream &stream, const OpenComicSource &source);
QDataStream &operator>>(QDataStream &stream, OpenComicSource &source);

QString getSettingsPath();
QString getCommonSettingsPath();
QString getCommonSettingsFilePath();
QString getPluginsPath();
QString getImageFormatsPluginsPath();
void initializeSharedPluginPaths();

// Copies the common settings file and the plugin folder of `previous` into `current` when
// `current` does not have them yet. The primitive behind migrateCommonSettings(), with the
// two folders as arguments so a test never has to touch the user's settings. Returns whether
// anything was copied. `previous` is left untouched.
bool copyCommonSettings(const QString &previous, const QString &current);

// Gives an installation that shared `YACReaderCommon.ini` with the official app its own
// file, in the folder of this product. The shared file stays where it is: the official app
// still reads it.
void migrateCommonSettings();
QString colorToName(LabelColors colors);
QString labelColorToRGBString(LabelColors color);
QLibrary *load7zLibrary();

void iterate(const QModelIndex &index,
             const QAbstractItemModel *model,
             const std::function<bool(const QModelIndex &)> &iteration);

// TODO: remove all the dataPath variants and always use the root folder of a library `libraryPath` to get all the paths.
struct LibraryPaths {
    LibraryPaths() = delete; // Prevent instantiation

    // unified-library: Uni keeps its database, covers and backups in a hidden folder of its own,
    // so an official YACReader can own the same comic folder without sharing a database, being
    // upgraded by it, or blocking it. Both names start with a dot and the scanners only list
    // visible entries, so neither version walks into the other one's folder.
    static QString libraryDataDirectoryName() // the folder Uni creates and owns
    {
        return QStringLiteral(".yacreaderunilibrary");
    }

    static QString foreignLibraryDataDirectoryName() // the folder of an official YACReader
    {
        return QStringLiteral(".yacreaderlibrary");
    }

    static bool isLibraryDataDirectoryName(const QString &name)
    {
        return name == libraryDataDirectoryName() || name == foreignLibraryDataDirectoryName();
    }

    // The root of the library a comic belongs to, found by walking up from the comic until a
    // metadata folder with a database is met. Empty for a file that sits outside every library,
    // which is what tells the stores that keep data in the database to use their file fallback.
    // Both folder names are honoured: a library of the official version is readable, never
    // written, and its database is not the one these stores may use.
    static QString libraryRootContaining(const QString &path)
    {
        QDir directory = QFileInfo(path).absoluteDir();
        while (true) {
            if (QFileInfo::exists(QDir(directory.absolutePath()).filePath(libraryDataDirectoryName() + "/library.ydb")) ||
                QFileInfo::exists(QDir(directory.absolutePath()).filePath(foreignLibraryDataDirectoryName() + "/library.ydb"))) {
                return directory.absolutePath();
            }
            if (!directory.cdUp()) {
                return QString();
            }
        }
    }

    // The root of a library from a path that may point inside its metadata folder or at the
    // database itself, which is what the file dialogs and the models hand over.
    static QString libraryRootFromPath(const QString &path)
    {
        QString root = QDir::cleanPath(path);
        if (root.section('/', -1) == QStringLiteral("library.ydb"))
            root = root.section('/', 0, -2);
        if (isLibraryDataDirectoryName(root.section('/', -1)))
            root = root.section('/', 0, -2);
        return root;
    }

    // Whether a library root holds anything besides its own metadata folder(s). This is the
    // one test behind the read-only decision of a loaded library and the guard before a
    // scan: a root whose drive, share or folder is away for a moment answers false, and a
    // scan of it would remove every row it cannot see. Symlinks are not content, so a link
    // back into the library cannot keep such a scan alive.
    static bool libraryRootHasContent(const QString &libraryRoot);

    static QString libraryDataPath(const QString &libraryPath) // libraryPath + /.yacreaderunilibrary
    {
        return QDir(libraryPath).filePath(libraryDataDirectoryName());
    }

    // Read only, to copy a library created by an official YACReader into the folder above.
    static QString foreignLibraryDataPath(const QString &libraryPath) // libraryPath + /.yacreaderlibrary
    {
        return QDir(libraryPath).filePath(foreignLibraryDataDirectoryName());
    }

    static QString libraryDatabasePath(const QString &libraryPath) // libraryPath + /.yacreaderunilibrary/library.ydb
    {
        return QDir(libraryDataPath(libraryPath)).filePath("library.ydb");
    }

    static QString libraryCoversFolderPath(const QString &libraryPath) // libraryPath + /.yacreaderunilibrary/covers
    {
        return QDir(libraryDataPath(libraryPath)).filePath("covers");
    }

    // OCR captures: kept out of the comic folders (and the scanners) by living
    // next to the database, the same way the covers do.
    static QString libraryOcrImagesPath(const QString &libraryPath) // libraryPath + /.yacreaderunilibrary/img
    {
        return QDir(libraryDataPath(libraryPath)).filePath("img");
    }

    static QString libraryCoversPathFromLibraryDataPath(const QString &libraryDataPath) // libraryDataPath + /covers
    {
        return QDir(libraryDataPath).filePath("covers");
    }

    static QString coverPath(const QString &libraryPath, const QString &hash) // libraryPath + /.yacreaderunilibrary/covers/hash + .jpg
    {
        return QDir(libraryCoversFolderPath(libraryPath)).filePath(coverFileName(hash));
    }

    static QString libraryCustomFoldersCoverPath(const QString &libraryPath) // libraryPath + /.yacreaderunilibrary/covers/folders
    {
        return QDir(libraryCoversFolderPath(libraryPath)).filePath("folders");
    }

    static QString libraryCustomFoldersCoverPathFromLibraryDataPath(const QString &libraryDataPath)
    {
        return QDir(libraryCoversPathFromLibraryDataPath(libraryDataPath)).filePath("folders");
    }

    static QString customFolderCoverPath(const QString &libraryPath, const QString &folderId)
    {
        return QDir(libraryCustomFoldersCoverPath(libraryPath)).filePath(coverFileName(folderId));
    }

    static QString customFolderCoverPathFromDataPath(const QString &libraryDataPath, const QString &folderId)
    {
        return QDir(libraryCustomFoldersCoverPathFromLibraryDataPath(libraryDataPath)).filePath(coverFileName(folderId));
    }

    static QString libraryPlaceholdersCoverPathFromLibraryDataPath(const QString &libraryDataPath) // libraryDataPath + /covers/placeholders
    {
        return QDir(libraryCoversPathFromLibraryDataPath(libraryDataPath)).filePath("placeholders");
    }

    static QString placeholderCoverPathFromDataPath(const QString &libraryDataPath, const QString &coverKey) // libraryDataPath + /covers/placeholders/coverKey + .jpg
    {
        return QDir(libraryPlaceholdersCoverPathFromLibraryDataPath(libraryDataPath)).filePath(coverFileName(coverKey));
    }

    static QString coverPathFromLibraryDataPath(const QString &libraryDataPath, const QString &hash) // libraryDataPath + /covers/hash + .jpg
    {
        return QDir(libraryCoversPathFromLibraryDataPath(libraryDataPath)).filePath(coverFileName(hash));
    }

    static QString coverFileName(const QString &id) // id + .jpg (it can be a comic hash or a folder id)
    {
        return id + ".jpg";
    }

    static QString idPath(const QString &libraryPath) // libraryPath + /.yacreaderunilibrary/id
    {
        return QDir(libraryDataPath(libraryPath)).filePath("id");
    }

    // The comics waiting in the trash, so they can be restored or deleted for good. It lives
    // next to the database, so moving or backing up the data folder keeps it together with the
    // rows that point into it.
    static QString libraryTrashFolderPath(const QString &libraryPath) // libraryPath + /.yacreaderunilibrary/trash
    {
        return QDir(libraryDataPath(libraryPath)).filePath("trash");
    }

    static QString trashFolderPathFromDataPath(const QString &libraryDataPath) // libraryDataPath + /trash
    {
        return QDir(libraryDataPath).filePath("trash");
    }
};

} // namespace YACReader

Q_DECLARE_METATYPE(YACReader::OpenComicSource::Source)
Q_DECLARE_METATYPE(YACReader::OpenComicSource)
Q_DECLARE_METATYPE(YACReader::FileType)

#endif
