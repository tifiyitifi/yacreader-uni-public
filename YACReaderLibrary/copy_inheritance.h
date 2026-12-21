#ifndef COPY_INHERITANCE_H
#define COPY_INHERITANCE_H

#include <QString>
#include <QtGlobal>

// What a scan has to copy from the comic a page-edit copy was made from. The
// reader sends this with the file it wants the library to register; the scan
// resolves the copy by its path relative to the library root, because the
// folder id it registers in is not enough to tell one file from another.
struct CopyInheritance {
    qint64 sourceComicInfoId = 0;
    // Relative to the library root, with '/' separators and a leading slash,
    // the same shape LibraryCreator uses for every scanned file.
    QString copyRelativePath;
    bool metadata = false;
    bool lists = false;

    bool valid() const
    {
        return sourceComicInfoId > 0 && !copyRelativePath.isEmpty() && metadata;
    }
};

#endif // COPY_INHERITANCE_H
