#ifndef YACREADER_FEATURE_GUIDE_H
#define YACREADER_FEATURE_GUIDE_H

#include <QString>

namespace YACReader {

// The reader's features, written out for the About dialog: one section per area, one row per
// feature, and the key that is currently bound to it. The keys are read when the page is
// built, so the guide follows the user's shortcut settings instead of drifting from them.
QString featureGuideHtml();

}

#endif // YACREADER_FEATURE_GUIDE_H
