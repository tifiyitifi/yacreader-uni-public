#ifndef MISSING_COMIC_DIALOG_H
#define MISSING_COMIC_DIALOG_H

#include "missing_comic_state.h"

class QWidget;

namespace YACReader::MissingFiles {

// Asks what to do about a comic whose path is not on disk. The default answer
// is Action::None: the row is left alone, so a file on a drive that is only
// away for a while can open again later.
Action ask(QWidget *parent, const QString &absolutePath, const QString &libraryRoot, PathState state);

} // namespace YACReader::MissingFiles

#endif
