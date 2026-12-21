#ifndef WEBTOON_POSITION_H
#define WEBTOON_POSITION_H

namespace Webtoon {

// The exact slice of a sliced webtoon that was on screen: 0-based file page the
// top band of the slice opens on, the slice inside its run, and the global
// virtual page. `analysisVersion` and `slicingVersion` name the cut table the
// numbers belong to; a table made by another rule must not be read with them.
struct ReadingPosition {
    int sourcePage = -1;
    int sliceIndex = -1;
    int virtualPage = -1;
    int analysisVersion = 0;
    int slicingVersion = 0;

    bool isValid() const { return sourcePage >= 0 && sliceIndex >= 0 && virtualPage >= 0; }
};

// `numberingFinal` is false while the cut table is still being built: the
// virtual page counts the runs not cut yet as one, so only the source page and
// slice decide then. A final table has to map them to the stored virtual page.
inline bool readingPositionFits(const ReadingPosition &saved, int analysisVersion, int slicingVersion,
                                int actualVirtualPage, bool numberingFinal)
{
    if (!saved.isValid()) {
        return false;
    }
    if (saved.analysisVersion != analysisVersion || saved.slicingVersion != slicingVersion) {
        return false;
    }
    return !numberingFinal || saved.virtualPage == actualVirtualPage;
}

} // namespace Webtoon

#endif
