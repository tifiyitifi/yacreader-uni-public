#include "QsLog.h"
#include "QsLogDest.h"
#include "app_language_utils.h"
#include "appearance_configuration.h"
#include "exit_check.h"
#include "main_window_viewer.h"
#include "theme_manager.h"
#include "theme_repository.h"
#include "yacreader_global.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QImageReader>

using namespace QsLogging;
using namespace YACReader;

#if defined(WIN32) && defined(_DEBUG)
#define _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#define DEBUG_NEW new (_NORMAL_BLOCK, __FILE__, __LINE__)
#define new DEBUG_NEW
#endif

#ifdef Q_OS_MACOS
#include <QEvent>
#include <QFileOpenEvent>
class YACReaderApplication : public QApplication
{
public:
    YACReaderApplication(int &argc, char **argv)
        : QApplication(argc, argv)
    {
    }

    void setWindow(MainWindowViewer *w)
    {
        window = w;
    }

protected:
    bool event(QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::FileOpen:
            window->openComicFromPath(static_cast<QFileOpenEvent *>(event)->file());
            return true;
        default:
            return QApplication::event(event);
        }
    }

private:
    MainWindowViewer *window;
};
#endif

void messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    Q_UNUSED(context);

    QByteArray localMsg = msg.toLocal8Bit();
    switch (type) {
    case QtInfoMsg: {
        QLOG_INFO() << localMsg.constData();
        break;
    }
    case QtDebugMsg: {
        QLOG_DEBUG() << localMsg.constData();
        break;
    }

    case QtWarningMsg: {
        QLOG_WARN() << localMsg.constData();
        break;
    }

    case QtCriticalMsg: {
        QLOG_ERROR() << localMsg.constData();
        break;
    }

    case QtFatalMsg: {
        QLOG_FATAL() << localMsg.constData();
        break;
    }
    }
}

int main(int argc, char *argv[])
{
    qInstallMessageHandler(messageHandler);

    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    QImageReader::setAllocationLimit(0);

#ifdef Q_OS_WIN
    // Resize glitch (QTBUG-99602): the default FLIP_DISCARD swap chain of the embedded D3D11 window
    // (go to flow) is composited apart from the raster widgets, so it falls behind the layout
    // while resizing. The legacy (blit) swap chain model is composited with the parent window.
    if (!qEnvironmentVariableIsSet("QT_D3D_NO_FLIP"))
        qputenv("QT_D3D_NO_FLIP", "1");
#endif

#if defined(_MSC_VER) && defined(_DEBUG)
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif

#ifdef Q_OS_MACOS
    YACReaderApplication app(argc, argv);
#else
    QApplication app(argc, argv);
#endif

    app.setApplicationName("YACReader" YACREADER_APP_NAME_SUFFIX);
    app.setOrganizationName("YACReader");
    // A build that shared YACReaderCommon.ini with the official app keeps its settings.
    YACReader::migrateCommonSettings();
    YACReader::initializeSharedPluginPaths();

    // The appearance is shared with the library, so both applications read and write the
    // common file; the reader's own ini is only where it was stored before that.
    auto *appearanceConfig = new AppearanceConfiguration(
            YACReader::getCommonSettingsFilePath(),
            YACReader::getSettingsPath() + "/YACReader.ini", qApp);
    auto *themeRepo = new ThemeRepository(
            ":/themes", YACReader::getSettingsPath() + "/themes/user", "YACReader", minimumThemeVersion);
    ThemeManager::instance().initialize(appearanceConfig, themeRepo);

    if (QIcon::hasThemeIcon("YACReader")) {
        app.setWindowIcon(QIcon::fromTheme("YACReader"));
    }

    // simple commandline parser
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({ "loglevel", "Set log level. Valid values: trace, info, debug, warn, error.", "loglevel", "warning" });
    parser.addPositionalArgument("[File|Directory]", "File or directory to open.");
    QCommandLineOption comicId("comicId", "", "comicId");
    QCommandLineOption libraryId("libraryId", "", "libraryId");
    QCommandLineOption readingListId("readingListId", "", "readingListId");
    QCommandLineOption readingListEntryId("readingListEntryId", "", "readingListEntryId");
    // unified-library: which sibling list the library asked the reader to use
    QCommandLineOption unifiedOrder("unifiedOrder", "", "");
    QCommandLineOption unifiedSearchOrder("unifiedSearchOrder", "", "");
    // deleted: the reader walks the comics waiting in the library's `trash` folder
    QCommandLineOption trashOrder("trashOrder", "", "");
    // history: the reader follows the comics it was reading, the most recent first
    QCommandLineOption historyOrder("historyOrder", "", "");
    // history: the page it was opened from, when it is not the first one
    QCommandLineOption historyOffset("historyOffset", "", "historyOffset");
    QCommandLineOption historyEveryLibrary("historyEveryLibrary", "", "");
    // compare: the second comic of the side-by-side view. The first one is the one opened
    // with the usual arguments.
    QCommandLineOption comparePath("comparePath", "", "comparePath");
    QCommandLineOption compareComicId("compareComicId", "", "compareComicId");
    QCommandLineOption compareLibraryId("compareLibraryId", "", "compareLibraryId");
    // compare: the root of the library the second comic belongs to. The comic path is relative
    // to it, so the right pane cannot work it out from the file alone when the library is
    // showing a subfolder.
    QCommandLineOption compareRoot("compareRoot", "", "compareRoot");
    // compare-dupl: the comparison was started by the library, so the reader may run the
    // duplicate detection on its own (the panel setting). A plain `--comparePath` does not.
    QCommandLineOption compareFromLibrary("compareFromLibrary", "", "");
    // page-edit: the copy the library picked for the pair window. The original is
    // opened with the usual arguments; the copy is an absolute path because it can
    // sit outside every library.
    QCommandLineOption cutComparePath("cutComparePath", "", "cutComparePath");
    // page-edit: the original's own path. The positional argument of a library
    // launch is the library root, which is a folder, not the comic.
    QCommandLineOption cutCompareLeftPath("cutCompareLeftPath", "", "cutCompareLeftPath");
    QCommandLineOption cutComparePage("cutComparePage", "", "cutComparePage");
    readingListEntryId.setFlags(QCommandLineOption::HiddenFromHelp);
    unifiedOrder.setFlags(QCommandLineOption::HiddenFromHelp);
    unifiedSearchOrder.setFlags(QCommandLineOption::HiddenFromHelp);
    trashOrder.setFlags(QCommandLineOption::HiddenFromHelp);
    historyOrder.setFlags(QCommandLineOption::HiddenFromHelp);
    historyOffset.setFlags(QCommandLineOption::HiddenFromHelp);
    historyEveryLibrary.setFlags(QCommandLineOption::HiddenFromHelp);
    // compare
    comparePath.setFlags(QCommandLineOption::HiddenFromHelp);
    compareComicId.setFlags(QCommandLineOption::HiddenFromHelp);
    compareLibraryId.setFlags(QCommandLineOption::HiddenFromHelp);
    compareRoot.setFlags(QCommandLineOption::HiddenFromHelp);
    compareFromLibrary.setFlags(QCommandLineOption::HiddenFromHelp);
    cutComparePath.setFlags(QCommandLineOption::HiddenFromHelp);
    cutCompareLeftPath.setFlags(QCommandLineOption::HiddenFromHelp);
    cutComparePage.setFlags(QCommandLineOption::HiddenFromHelp);
    // hide comicId and libraryId from help
    comicId.setFlags(QCommandLineOption::HiddenFromHelp);
    libraryId.setFlags(QCommandLineOption::HiddenFromHelp);
    readingListId.setFlags(QCommandLineOption::HiddenFromHelp);

    // process
    parser.addOption(comicId);
    parser.addOption(libraryId);
    parser.addOption(readingListId);
    parser.addOption(readingListEntryId);
    parser.addOption(unifiedOrder);
    parser.addOption(unifiedSearchOrder);
    parser.addOption(trashOrder);
    parser.addOption(historyOrder);
    parser.addOption(historyOffset);
    parser.addOption(historyEveryLibrary);
    parser.addOption(comparePath);
    parser.addOption(compareComicId);
    parser.addOption(compareLibraryId);
    parser.addOption(compareRoot);
    parser.addOption(compareFromLibrary);
    parser.addOption(cutComparePath);
    parser.addOption(cutCompareLeftPath);
    parser.addOption(cutComparePage);
    parser.process(app);

    QString destLog = YACReader::getSettingsPath() + "/yacreader.log";
    QDir().mkpath(YACReader::getSettingsPath());

    Logger &logger = Logger::instance();
#ifdef QT_DEBUG
    logger.setLoggingLevel(QsLogging::TraceLevel);
#else
    logger.setLoggingLevel(QsLogging::ErrorLevel);
#endif

    if (parser.isSet("loglevel")) {
        if (parser.value("loglevel") == "trace") {
            logger.setLoggingLevel(QsLogging::TraceLevel);
        } else if (parser.value("loglevel") == "info") {
            logger.setLoggingLevel(QsLogging::InfoLevel);
        } else if (parser.value("loglevel") == "debug") {
            logger.setLoggingLevel(QsLogging::DebugLevel);
        } else if (parser.value("loglevel") == "warn") {
            logger.setLoggingLevel(QsLogging::WarnLevel);
        } else if (parser.value("loglevel") == "error") {
            logger.setLoggingLevel(QsLogging::ErrorLevel);
        } else {
            parser.showHelp();
        }
    }

    DestinationPtrU fileDestination(DestinationFactory::MakeFileDestination(
            destLog, LogRotationOption::EnableLogRotation, MaxSizeBytes(1048576), MaxOldLogCount(2)));
    DestinationPtrU debugDestination(DestinationFactory::MakeDebugOutputDestination());
    logger.addDestination(std::move(debugDestination));
    logger.addDestination(std::move(fileDestination));

    QSettings uiSettings(YACReader::getSettingsPath() + "/YACReader.ini", QSettings::IniFormat);
    YACReader::UiLanguage::applyLanguage("yacreader", uiSettings.value(UI_LANGUAGE).toString());
    auto mwv = new MainWindowViewer();

    // some arguments need to be parsed after MainWindowViewer creation
    QStringList arglist = parser.positionalArguments();
    if (parser.isSet(comicId) && parser.isSet(libraryId) && arglist.count() >= 1) {
        OpenComicSource source;

        if (parser.isSet(readingListId)) {
            source = OpenComicSource { OpenComicSource::ReadingList, parser.value(readingListId).toULongLong(), parser.value(readingListEntryId).toULongLong() };
        } else if (parser.isSet(unifiedOrder)) {
            source = OpenComicSource { OpenComicSource::Unified, 0, 0 };
        } else if (parser.isSet(unifiedSearchOrder)) {
            source = OpenComicSource { OpenComicSource::UnifiedSearch, 0, 0 };
        } else if (parser.isSet(trashOrder)) {
            source = OpenComicSource { OpenComicSource::Trash, 0, 0 };
        } else if (parser.isSet(historyOrder)) {
            source = OpenComicSource { OpenComicSource::History, 0, 0 };
            source.historyOffset = parser.value(historyOffset).toInt();
            source.historyEveryLibrary = parser.isSet(historyEveryLibrary);
        } else {
            source = OpenComicSource { OpenComicSource::Folder, 33 }; // Folder is not needed to get the comic information, the comid id points to a unique comic
        }

        mwv->open(arglist.at(0), parser.value(comicId).toULongLong(), parser.value(libraryId).toULongLong(), source);
    } else if (arglist.count() >= 1) {
        mwv->openComicFromPath(arglist.at(0));
    }

    // compare: the library hands over the second comic of a comparison; the first one is the
    // one opened above.
    if (parser.isSet(comparePath)) {
        mwv->compareWithPath(parser.value(comparePath),
                             parser.isSet(compareComicId) ? parser.value(compareComicId).toLongLong() : -1,
                             parser.isSet(compareLibraryId) ? parser.value(compareLibraryId).toULongLong() : 0,
                             parser.value(compareRoot),
                             parser.isSet(compareFromLibrary));
    }

    // page-edit: the library asked for the pair window; the original is the comic
    // opened above and the copy is its own path. The library sends the original's
    // path on its own because its positional argument is the library root; an
    // older library that sends none still has the comic as the first argument.
    if (parser.isSet(cutComparePath)) {
        const QString leftPath = parser.isSet(cutCompareLeftPath) ? parser.value(cutCompareLeftPath)
                                                                  : arglist.value(0);
        mwv->openCutCompareWindow(leftPath, parser.value(cutComparePath),
                                  parser.isSet(cutComparePage) ? parser.value(cutComparePage).toInt() : 0);
    }

#ifdef Q_OS_MACOS
    app.setWindow(mwv);
#endif
    mwv->show();
    int ret = app.exec();
    delete mwv;

    // Configuration::getConfiguration().save();
    YACReader::exitCheck(ret);
#ifdef Q_OS_WIN
    logger.shutDownLoggerThread();
#endif
    return ret;
}
