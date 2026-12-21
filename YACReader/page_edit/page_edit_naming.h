#ifndef YACREADER_PAGE_EDIT_NAMING_H
#define YACREADER_PAGE_EDIT_NAMING_H

#include "filename_template.h"

#include <QHash>
#include <QString>
#include <QStringList>

namespace YACReader {
namespace PageEdit {

// The name of the copy: the original name, "edit" and the first free number.
// A book already named that way counts as the original of its own family, so
// editing `foo-edit-1.cbz` produces `foo-edit-2.cbz` instead of
// `foo-edit-1-edit-1.cbz`.
QString defaultNamePattern();

struct NameRequest {
    // Folder the copy goes to. The template may add subdirectories.
    QString directory;
    // The pattern; defaultNamePattern() when empty.
    QString pattern;
    // The book being edited. Supplies {name} and, unless outputSuffix says
    // otherwise, the extension of the copy.
    QString sourcePath;
    // The extension of the copy, without the dot. Empty inherits the one of the
    // source; the save dialog passes outputSuffixFor(), so a rar source becomes
    // a .cbz instead of a file that claims to be rar.
    QString outputSuffix;
    // {series}, {number}, {title}, ... The keys are matched case-insensitively.
    QHash<QString, QString> metadata;
    int totalPages = 0;
    int removedPages = 0;
};

struct NameOutcome {
    bool valid = false;
    QString error;
    // Full path of the copy, with the first {index} whose file does not exist.
    QString path;
    QString relativePath;
    int index = 1;
    // Tags the pattern used that have no value; reported, not fatal.
    QStringList unknownTags;
    bool overPathLimit = false;
};

NameOutcome renderName(const NameRequest &request);

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_NAMING_H
