#ifndef YACREADER_FILENAME_TEMPLATE_H
#define YACREADER_FILENAME_TEMPLATE_H

#include <QHash>
#include <QString>
#include <QStringList>

namespace YACReader {

struct FileNameResult {
    QString relativePath;
    QString absolutePath;
    bool valid = false;
    QString error;
    // Tags the template used that have no value source here. They are kept in
    // the name as typed so a typo is visible instead of silently vanishing; the
    // caller reports them without blocking the save.
    QStringList unknownTags;
    // Length of the full path before it was shortened to fit. The caller refuses
    // to save when overPathLimit is set, so the user decides which part to cut.
    int pathLength = 0;
    int maxPathLength = 0;
    bool overPathLimit = false;
    // Set when balanceLength fitted the path by shortening tag values (N36).
    // overPathLimit stays false, so the caller saves the shortened name and
    // can tell the reader what happened.
    bool shortened = false;
};

// Renders a file name from a pattern and a table of tag values. The syntax and
// sanitizing rules follow PixivBatchDownloader's FileName/FileNameNormalize
// helpers, which the OCR capture templates were written against: `[...]`
// optional segments, separator cleanup around empty tags, full-width
// Windows-illegal characters and reserved device names.
//
// What is specific to one use (which tags exist, how an empty value is decided,
// the extension that has to be kept) belongs to the caller: it fills `values`
// and passes the matching Options.
class FileNameTemplate
{
public:
    struct Options {
        // Appended to the last component when the pattern does not already end
        // with it, e.g. ".png". Empty means "the pattern decides".
        QString extension;
        // Used when every component of the pattern resolves to nothing.
        QString fallbackStem;
        int maxComponentLength = 120;
        int maxPathLength = 240;
        // When true, a path over maxPathLength is fitted by shortening the tag
        // values instead of being reported over the limit. The tags in
        // balanceTags are shortened together (the longest first, keeping both
        // ends of each value); the tags in balanceFallbackTags are shortened
        // only when those are not enough, so the recognized text survives a
        // long comic name. A path that fits is never touched.
        bool balanceLength = false;
        QStringList balanceTags;
        QStringList balanceFallbackTags;
    };

    FileNameTemplate(QString pattern, Options options);

    QString pattern() const;
    void setPattern(const QString &pattern);
    const Options &options() const;

    FileNameResult render(const QHash<QString, QString> &values, const QString &outputDirectory) const;

    // Escapes one path component. `keepExtension` preserves the `.png` suffix
    // when the component is shortened.
    static QString sanitizeComponent(const QString &value, bool keepExtension = false, int maxLength = 120);

    // `_2`, `_3`, ... before the suffix; `overwrite` returns the path unchanged.
    static QString nextAvailablePath(const QString &path, bool overwrite);

    static int maxPathLength();

private:
    QString templateText;
    Options settings;
};

} // namespace YACReader

#endif // YACREADER_FILENAME_TEMPLATE_H
