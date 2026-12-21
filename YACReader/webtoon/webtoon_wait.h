#ifndef WEBTOON_WAIT_H
#define WEBTOON_WAIT_H

#include "../../common/archive_solid.h"

#include <QVector>

namespace Webtoon {

// Where the state of the open book came from: nothing stored (fresh) or some
// saved measurement adopted from the library database, the cache or the log.
enum class MeasurementOrigin {
    Fresh,
    Resumed
};

enum class WaitReason {
    FirstMeasurement,
    ResumedMeasurement,
    SolidArchive
};

struct WaitFacts {
    MeasurementOrigin origin = MeasurementOrigin::Fresh;
    ArchiveSolid archiveSolid = ArchiveSolid::Unknown;
    // There is measurement work left for a book known to be a webtoon.
    bool measuring = false;
    // The page on screen is waiting for its bytes.
    bool pageWaiting = false;
};

// Reasons a wait is explained to the reader, in the order the panel shows them.
// An empty list means nothing detected explains a wait; an unknown solid state
// never yields SolidArchive.
QVector<WaitReason> waitReasons(const WaitFacts &facts);

} // namespace Webtoon

#endif // WEBTOON_WAIT_H
