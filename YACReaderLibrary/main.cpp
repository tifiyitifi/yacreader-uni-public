#include "library_window.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QSettings>
#include <QSysInfo>
#if !defined use_unarr && !defined use_libarchive
#include <QLibrary>
#endif
#include "app_language_utils.h"
#include "appearance_configuration.h"
#include "comic_db.h"
#include "data_base_management.h"
#include "db_helper.h"
#include "exit_check.h"
#include "theme_manager.h"
#include "theme_repository.h"
#include "yacreader_global.h"
#include "yacreader_http_server.h"
#include "yacreader_libraries.h"
#include "yacreader_local_server.h"

#include <QCommandLineParser>
#include <QImageReader>

#include <utility>
#ifdef Q_OS_MACOS
#include "trayhandler.h"
#endif

#include "QsLog.h"
#include "QsLogDest.h"

#define PICTUREFLOW_QT4 1

// Server interface
YACReaderHttpServer *httpServer;

using namespace QsLogging;

void logSystemAndConfig()
{
    QLOG_INFO() << "---------- System & configuration ----------";
    QLOG_INFO() << "YACReader version:" << VERSION;
    QLOG_INFO() << "Qt version:" << qVersion();
    QLOG_INFO() << "OS:" << QSysInfo::prettyProductName() << "Version: " << QSysInfo::productVersion();
    QLOG_INFO() << "Kernel:" << QSysInfo::kernelType() << QSysInfo::kernelVersion() << "Architecture:" << QSysInfo::currentCpuArchitecture() << "ABI:" << QSysInfo::buildAbi();

#if !defined use_unarr && !defined use_libarchive
#ifdef Q_OS_WIN
    if (QLibrary::isLibrary(QApplication::applicationDirPath() + "/utils/7z.dll"))
#elif defined Q_OS_UNIX && !defined Q_OS_MACOS
    if (QLibrary::isLibrary(QString(LIBDIR) + "/yacreader/7z.so") | QLibrary::isLibrary(QString(LIBDIR) + "/7zip/7z.so"))
#else
    if (QLibrary::isLibrary(QApplication::applicationDirPath() + "/utils/7z.so"))
#endif
        QLOG_INFO() << "7z : found";
    else
        QLOG_ERROR() << "7z : not found";
#elif defined use_libarchive
    QLOG_INFO() << "using libarchive decompression backend";
#else // use_unarr
    QLOG_INFO() << "using unarr decompression backend";
#endif // use_unarr

#if defined Q_OS_UNIX && !defined Q_OS_MACOS
    if (QFileInfo(QString(BINDIR) + "/qrencode").exists())
#else
    if (QFileInfo(QApplication::applicationDirPath() + "/utils/qrencode.exe").exists() || QFileInfo("./util/qrencode").exists())
#endif
        QLOG_INFO() << "qrencode : found";
    else
        QLOG_INFO() << "qrencode : not found";

    QSettings settings(YACReader::getSettingsPath() + "/YACReaderLibrary.ini", QSettings::IniFormat);
    settings.beginGroup("libraryConfig");
    if (settings.value(SERVER_ON, true).toBool())
        QLOG_INFO() << "server : enabled";
    else
        QLOG_INFO() << "server : disabled";

    auto libraries = DBHelper::getLibraries().getLibraries();
    QLOG_INFO() << "Libraries: ";
    for (const auto &library : std::as_const(libraries)) {
        QLOG_INFO() << "    " << library;
        auto access = DataBaseManagement::getDatabaseAccess(library.getPath());
        QLOG_INFO() << "     > STATUS: " << access;
    }
    QLOG_INFO() << "--------------------------------------------";
}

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

int main(int argc, char **argv)
{
    qInstallMessageHandler(messageHandler);

    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    QImageReader::setAllocationLimit(0);

#ifdef Q_OS_WIN
    // Resize glitch (QTBUG-99602): the default FLIP_DISCARD swap chain of the embedded D3D11 windows
    // (3D flow, QML views) is composited apart from the raster widgets, so it falls behind the layout
    // while resizing. The legacy (blit) swap chain model is composited with the parent window.
    if (!qEnvironmentVariableIsSet("QT_D3D_NO_FLIP"))
        qputenv("QT_D3D_NO_FLIP", "1");
#endif

#ifdef Q_OS_LINUX
    // Reproducible builds (Flatpak, Nix, distro packages) give QML files a fixed timestamp, so the
    // QML disk cache is never invalidated and stale compiled QML is loaded after updates.
    if (!qEnvironmentVariableIsSet("QML_DISABLE_DISK_CACHE") && !qEnvironmentVariableIsSet("QML_FORCE_DISK_CACHE"))
        qputenv("QML_DISABLE_DISK_CACHE", "1");
#endif

    QApplication app(argc, argv);

    app.setApplicationName("YACReaderLibrary" YACREADER_APP_NAME_SUFFIX);
    app.setOrganizationName("YACReader");
    app.setApplicationVersion(VERSION);
    // A build that shared YACReaderCommon.ini with the official app keeps its settings.
    YACReader::migrateCommonSettings();
    YACReader::initializeSharedPluginPaths();

    // Theme initialization: the appearance is shared with the reader, so both applications
    // read and write the common file; the library's own ini is only where it was stored before.
    auto *appearanceConfig = new AppearanceConfiguration(
            YACReader::getCommonSettingsFilePath(),
            YACReader::getSettingsPath() + "/YACReaderLibrary.ini", qApp);
    auto *themeRepo = new ThemeRepository(
            ":/themes", YACReader::getSettingsPath() + "/themes/user", "YACReaderLibrary", minimumThemeVersion);
    ThemeManager::instance().initialize(appearanceConfig, themeRepo);

    // Set window icon according to Freedesktop icon specification
    // This is mostly relevant for Linux and other Unix systems
    if (QIcon::hasThemeIcon("YACReaderLibrary")) {
        app.setWindowIcon(QIcon::fromTheme("YACReaderLibrary"));
    }
    // TODO: We might want to add a fallback icon here.

    QString destLog = YACReader::getSettingsPath() + "/yacreaderlibrary.log";
    QDir().mkpath(YACReader::getSettingsPath());

    Logger &logger = Logger::instance();
#ifdef QT_DEBUG
    logger.setLoggingLevel(QsLogging::TraceLevel);
#else
    logger.setLoggingLevel(QsLogging::ErrorLevel);
#endif

    DestinationPtrU fileDestination(DestinationFactory::MakeFileDestination(
            destLog, LogRotationOption::EnableLogRotation, MaxSizeBytes(1048576), MaxOldLogCount(2)));
    DestinationPtrU debugDestination(DestinationFactory::MakeDebugOutputDestination());
    logger.addDestination(std::move(debugDestination));
    logger.addDestination(std::move(fileDestination));

    QSettings uiSettings(YACReader::getSettingsPath() + "/YACReaderLibrary.ini", QSettings::IniFormat);
    uiSettings.beginGroup("libraryConfig");
    QString selectedLanguage = uiSettings.value(UI_LANGUAGE).toString();
    uiSettings.endGroup();
    YACReader::UiLanguage::applyLanguage("yacreaderlibrary", selectedLanguage);

    /*QTranslator viewerTranslator;
    #if defined Q_OS_UNIX && !defined Q_OS_MACOS
        viewerTranslator.load(QString(DATADIR) + "/yacreader/languages/yacreader_" + sufix);
    #else
        viewerTranslator.load(QCoreApplication::applicationDirPath() + "/languages/yacreader_" + sufix);
    #endif
        app.installTranslator(&viewerTranslator);*/

    qRegisterMetaType<ComicDB>("ComicDB");

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({ "loglevel", "Set log level. Valid values: trace, info, debug, warn, error.", "loglevel", "warning" });
    // locate-in-library: the reader starts the library on a comic when none is running. The
    // request travels on the command line because there is no window yet to answer it.
    parser.addOption({ "locate-library-root", "Show a comic of the library rooted here when the window opens.", "path" });
    parser.addOption({ "locate-comic", "The database id of the comic to show in the library window.", "id" });
    parser.process(app);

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

    QLOG_INFO() << "YACReaderLibrary attempting to start";

    logSystemAndConfig();

    if (YACReaderLocalServer::isRunning()) // only a single instance of YACReaderLibrary is allowed
    {
        QLOG_WARN() << "another instance of YACReaderLibrary is running";
#ifdef Q_OS_WIN
        logger.shutDownLoggerThread();
#endif
        return 0;
    }

    QLOG_INFO() << "YACReaderLibrary starting";

#ifdef SERVER_RELEASE
    QSettings *settings = new QSettings(YACReader::getSettingsPath() + "/YACReaderLibrary.ini", QSettings::IniFormat);
    settings->beginGroup("libraryConfig");

    httpServer = new YACReaderHttpServer();

    if (settings->value(SERVER_ON, true).toBool()) {
        httpServer->start();
    }
#endif

    auto localServer = new YACReaderLocalServer();

    auto mw = new LibraryWindow();
    mw->setLocalServer(localServer);

    mw->connect(localServer, &YACReaderLocalServer::comicUpdated, mw, &LibraryWindow::updateViewsOnComicUpdate, Qt::QueuedConnection);
    mw->connect(localServer, &YACReaderLocalServer::comicDeleted, mw, &LibraryWindow::updateViewsOnComicRemoved, Qt::QueuedConnection);
    mw->connect(httpServer, &YACReaderHttpServer::comicUpdated, mw, &LibraryWindow::updateViewsOnComicUpdateWithId, Qt::QueuedConnection);
    mw->connect(httpServer, &YACReaderHttpServer::libraryContentChanged, mw, &LibraryWindow::updateViewsOnLibraryContentChanged, Qt::QueuedConnection);
    // connections to localServer

    // start as tray
    if (!settings->value(START_TO_TRAY, false).toBool() || !settings->value(CLOSE_TO_TRAY, false).toBool()) {
        mw->show();
    }
#ifdef Q_OS_MACOS
    else {
        OSXHideDockIcon();
    }
#endif

    // locate-in-library: the reader started this window on a comic, so show it once the
    // models the constructor loaded are in place. The window brings itself to the front.
    if (parser.isSet("locate-library-root") && parser.isSet("locate-comic")) {
        QString locateError;
        if (!mw->locateComicInLibrary(parser.value("locate-library-root"),
                                      parser.value("locate-comic").toULongLong(), &locateError) &&
            !locateError.isEmpty()) {
            QLOG_WARN() << "locate-in-library:" << locateError;
        }
    }

    app.installEventFilter(mw);

    int ret = app.exec();

    QLOG_INFO() << "YACReaderLibrary closed with exit code :" << ret;

    YACReader::exitCheck(ret);

    // shutdown
    httpServer->stop();
    delete httpServer;
    localServer->close();
    delete localServer;
    delete mw;
#ifdef Q_OS_WIN
    logger.shutDownLoggerThread();
#endif
    return ret;
}
