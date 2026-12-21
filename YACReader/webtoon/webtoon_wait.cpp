#include "webtoon_wait.h"

namespace Webtoon {

QVector<WaitReason> waitReasons(const WaitFacts &facts)
{
    QVector<WaitReason> reasons;
    if (facts.measuring) {
        reasons.append(facts.origin == MeasurementOrigin::Fresh ? WaitReason::FirstMeasurement
                                                                : WaitReason::ResumedMeasurement);
    }
    // The solid sentence is only for an archive the backend reported solid, and
    // only while it explains a wait: a measurement or a page still being read.
    if (facts.archiveSolid == ArchiveSolid::Solid && (facts.measuring || facts.pageWaiting)) {
        reasons.append(WaitReason::SolidArchive);
    }
    return reasons;
}

} // namespace Webtoon
