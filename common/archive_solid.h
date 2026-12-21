#ifndef ARCHIVE_SOLID_H
#define ARCHIVE_SOLID_H

// Whether a comic archive stores its entries as one solid stream, where reading
// an entry means unpacking the entries before it first. `Unknown` means the
// backend cannot tell; callers must not claim the archive is solid then.
enum class ArchiveSolid {
    Unknown,
    NotSolid,
    Solid
};

#endif // ARCHIVE_SOLID_H
