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

// Shows the confirmation for the Trash page's action that sends waiting comics to the
// computer's recycle bin. It always asks and opens with the focus on No; `comicPaths` are
// the absolute paths of the stored files. Returns true when the move should go ahead.
bool confirmRecycleTrashComic(QWidget *parent, const QStringList &comicPaths = { });

// Shows the confirmation for the Trash page's action that permanently deletes waiting
// comics and states that the files cannot be recovered. It always asks and opens with the
// focus on No. Returns true when the deletion should go ahead.
bool confirmPermanentTrashComic(QWidget *parent, const QStringList &comicPaths = { });

// Delete does nothing in the Trash page: there is only a permanent deletion left.
void showTrashComicWarning(QWidget *parent, const QStringList &comicPaths = { });

// Shows `filePath` in the system file manager, selecting the file itself. When the file
// no longer exists it opens its parent folder instead; with an empty path it does
// nothing. Returns whether anything was opened.
bool revealInFileManager(const QString &filePath);

// The paths a list reveal asks the file manager for: one per folder, in the order
// the folders first appear, so opening a selection of many files does not open a
// window per file. A missing first file yields to an existing file of its folder.
QStringList fileManagerRevealTargets(const QStringList &filePaths);

// Deduplicates `filePaths`, opens each folder once (see fileManagerRevealTargets)
// and reveals its file there, in order. An empty result counts as "nothing opened".
bool revealInFileManagerList(const QStringList &filePaths);

}

#endif // DELETE_WARNING_H
