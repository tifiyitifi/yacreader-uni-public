#include "dupl_export.h"

#include <QDir>
#include <QFileInfo>

namespace YACReader {
namespace Compare {
namespace Dupl {

namespace {

QString baseNameOf(const QString &path)
{
    return QFileInfo(path).completeBaseName();
}

QString folderOf(const QString &path)
{
    return QFileInfo(path).absolutePath();
}

}

QString defaultExportDirectory(ExportSlot slot, const QString &leftPath, const QString &rightPath)
{
    switch (slot) {
    case ExportSlot::Left:
        return folderOf(leftPath);
    case ExportSlot::Right:
        return folderOf(rightPath);
    case ExportSlot::Merged:
        return folderOf(leftPath);
    }
    return folderOf(leftPath);
}

QString defaultExportFileName(ExportSlot slot, const QString &leftPath, const QString &rightPath)
{
    if (slot == ExportSlot::Merged)
        return baseNameOf(leftPath) + QStringLiteral(" + ") + baseNameOf(rightPath) + QStringLiteral(".cbz");

    const QString own = slot == ExportSlot::Left ? leftPath : rightPath;
    return baseNameOf(own) + QStringLiteral(" (export).cbz");
}

QString resolvedExportDirectory(const ExportDestination &destination, ExportSlot slot,
                                const QString &leftPath, const QString &rightPath)
{
    const QString chosen = destination.directory.trimmed();
    if (chosen.isEmpty())
        return defaultExportDirectory(slot, leftPath, rightPath);
    return QDir::cleanPath(chosen);
}

QString resolvedExportFileName(const ExportDestination &destination, ExportSlot slot,
                               const QString &leftPath, const QString &rightPath)
{
    QString name = destination.fileName.trimmed();
    if (name.isEmpty())
        name = defaultExportFileName(slot, leftPath, rightPath);
    if (!name.endsWith(QStringLiteral(".cbz"), Qt::CaseInsensitive))
        name += QStringLiteral(".cbz");
    return name;
}

bool exportFileNameIsValid(const QString &requested)
{
    return exportFileNameProblem(requested).isEmpty();
}

QString exportFileNameProblem(const QString &requested)
{
    const QString name = requested.trimmed();
    if (name.isEmpty())
        return QString();
    if (name == QStringLiteral(".") || name == QStringLiteral(".."))
        return QStringLiteral("The file name cannot be . or ..");
    for (const QChar ch : name) {
        const ushort code = ch.unicode();
        if (code < 0x20 || code == 0x3c || code == 0x3e || code == 0x3a || code == 0x22 || code == 0x2f || code == 0x5c || code == 0x7c || code == 0x3f || code == 0x2a) {
            return QStringLiteral("The file name cannot contain \\ / : * ? \" < > |");
        }
    }
    if (name.endsWith(QLatin1Char(' ')) || name.endsWith(QLatin1Char('.')))
        return QStringLiteral("The file name cannot end with a space or a dot");
    return QString();
}

QString freeExportFilePath(const QString &directory, const QString &fileName, const QSet<QString> &reserved)
{
    const QDir dir(directory);
    const auto free = [&reserved](const QString &path) {
        return !QFileInfo::exists(path) && !reserved.contains(path.toLower());
    };

    QString candidate = dir.filePath(fileName);
    if (free(candidate))
        return candidate;

    const QFileInfo info(fileName);
    const QString base = info.completeBaseName();
    const QString suffix = info.suffix().isEmpty() ? QStringLiteral("cbz") : info.suffix();
    for (int number = 2;; ++number) {
        candidate = dir.filePath(QStringLiteral("%1 (%2).%3").arg(base).arg(number).arg(suffix));
        if (free(candidate))
            return candidate;
    }
}

QString exportedPageName(int number, int total, const QString &suffix)
{
    int width = 0;
    for (int count = qMax(1, total); count > 0; count /= 10)
        ++width;
    width = qMax(2, width);
    return QStringLiteral("%1%2").arg(number, width, 10, QChar('0')).arg(suffix);
}

}
}
}
