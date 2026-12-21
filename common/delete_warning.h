#ifndef DELETE_WARNING_H
#define DELETE_WARNING_H

#include "yacreader_global.h"

#include <QStringList>

class QWidget;

namespace YACReader {

// Shows the explanation of the current policy before a normal deletion. It always asks;
// Delete answers the question with Yes. Returns true when the deletion should go ahead.
bool confirmComicDeletion(QWidget *parent, const DeletePreferences &preferences);

// Shows the confirmation for a permanent deletion from the Trash. It always asks and opens
// with the focus on No; Delete answers it with Yes. `comicPaths` are the absolute paths of
// the files about to be deleted; when they are given the dialog shows where they are and
// lets the user open that folder first. Returns true when the deletion should go ahead.
bool confirmPermanentComicDeletion(QWidget *parent, const QStringList &comicPaths = { });

// Delete does nothing in the Trash page: there is only a permanent deletion left.
void showTrashComicWarning(QWidget *parent, const QStringList &comicPaths = { });

// Shows `filePath` in the system file manager, selecting the file itself. When the file
// no longer exists it opens its parent folder instead; with an empty path it does
// nothing. Returns whether anything was opened.
bool revealInFileManager(const QString &filePath);

// Deduplicates `filePaths` and reveals each one, in order. An empty result after
// deduplication counts as "nothing opened".
bool revealInFileManagerList(const QStringList &filePaths);

}

#endif // DELETE_WARNING_H
