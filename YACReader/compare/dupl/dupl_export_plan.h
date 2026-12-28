#ifndef YACREADER_COMPARE_DUPL_EXPORT_PLAN_H
#define YACREADER_COMPARE_DUPL_EXPORT_PLAN_H

#include "dupl_session.h"

namespace YACReader {
namespace Compare {
namespace Dupl {

// The export plan of a pair of books: the keep/delete marks, the explicit merged-page order
// and the files of the last export. It is deliberately runtime data, not part of the session
// file: closing the comparison and opening the same pair again in the same application run
// finds it, while a full restart starts clean. The analysis session is separate and keeps its
// own persisted data.
void saveRuntimeExportPlan(const Session &session);
void applyRuntimeExportPlan(Session &session);
void forgetRuntimeExportPlans();

} // namespace Dupl
} // namespace Compare
} // namespace YACReader

#endif // YACREADER_COMPARE_DUPL_EXPORT_PLAN_H
