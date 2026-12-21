#include "missing_comic_state.h"
#include "yacreader_global.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace YACReader::MissingFiles;

class MissingComicTest : public QObject
{
    Q_OBJECT

private slots:
    void aPresentFileIsNotMissing();
    void aMissingFileInAnExistingFolderCanUpdateThatFolder();
    void aMissingFileWhoseFolderIsGoneNeedsALibraryUpdate();
    void anUnavailableLibraryRootIsNotAMissingComic();
    void anEmptyLibraryRootOffersNoUpdate();
    void aFolderComicIsNotMissing();
    void theDefaultChoiceKeepsTheComic();
};

namespace {
void writeFile(const QString &path)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("pages");
}
}

void MissingComicTest::aPresentFileIsNotMissing()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(QDir(library.path()).mkpath(QStringLiteral("series")));
    writeFile(QDir(library.path()).filePath(QStringLiteral("series/book-a.cbz")));

    QCOMPARE(classifyPath(library.path(), QStringLiteral("/series/book-a.cbz")), PathState::Present);
}

void MissingComicTest::aMissingFileInAnExistingFolderCanUpdateThatFolder()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(QDir(library.path()).mkpath(QStringLiteral("series")));

    QCOMPARE(classifyPath(library.path(), QStringLiteral("/series/book-a.cbz")), PathState::FileMissingFolderPresent);
    const auto choices = choicesFor(PathState::FileMissingFolderPresent);
    QVERIFY(choices.updateFolder);
    QVERIFY(choices.updateLibrary);
}

void MissingComicTest::aMissingFileWhoseFolderIsGoneNeedsALibraryUpdate()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());

    QCOMPARE(classifyPath(library.path(), QStringLiteral("/gone/book-a.cbz")), PathState::FolderMissing);
    const auto choices = choicesFor(PathState::FolderMissing);
    QVERIFY(!choices.updateFolder);
    QVERIFY(choices.updateLibrary);
}

void MissingComicTest::anUnavailableLibraryRootIsNotAMissingComic()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    const auto unavailable = QDir(library.path()).filePath(QStringLiteral("unplugged"));

    QCOMPARE(classifyPath(unavailable, QStringLiteral("/series/book-a.cbz")), PathState::LibraryUnavailable);
    const auto choices = choicesFor(PathState::LibraryUnavailable);
    QVERIFY(!choices.updateFolder);
    QVERIFY(!choices.updateLibrary);
}

void MissingComicTest::anEmptyLibraryRootOffersNoUpdate()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    // The root is there, but only its own metadata folder is left in it: the
    // comics are away, exactly like a disconnected drive.
    QVERIFY(QDir(library.path()).mkpath(YACReader::LibraryPaths::libraryDataDirectoryName()));

    QCOMPARE(classifyPath(library.path(), QStringLiteral("/series/book-a.cbz")), PathState::LibraryEmpty);
    const auto choices = choicesFor(PathState::LibraryEmpty);
    QVERIFY(!choices.updateFolder);
    QVERIFY(!choices.updateLibrary);
}

void MissingComicTest::aFolderComicIsNotMissing()
{
    QTemporaryDir library;
    QVERIFY(library.isValid());
    QVERIFY(QDir(library.path()).mkpath(QStringLiteral("series/book-a")));

    QCOMPARE(classifyPath(library.path(), QStringLiteral("/series/book-a")), PathState::Present);
}

void MissingComicTest::theDefaultChoiceKeepsTheComic()
{
    QCOMPARE(defaultAction(), Action::None);
}

QTEST_GUILESS_MAIN(MissingComicTest)

#include "main.moc"
