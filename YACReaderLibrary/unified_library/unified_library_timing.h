#ifndef UNIFIED_LIBRARY_TIMING_H
#define UNIFIED_LIBRARY_TIMING_H

#include <QDebug>
#include <QElapsedTimer>
#include <QString>
#include <QtGlobal>

namespace UnifiedLibrary {

// How long the parts of the unified page take. The order is a full scan of every library and
// a page is 500 rows, so "the list feels slow" needs numbers before it can be fixed; a
// reader that is waiting for the window to answer is the case that matters most.
//
// Off unless YACREADER_UNIFIED_TIMING=1 is in the environment: the lines go to the log of
// the application, which is where a performance report is collected.
inline bool timingEnabled()
{
    static const bool enabled = qEnvironmentVariableIsSet("YACREADER_UNIFIED_TIMING");
    return enabled;
}

// Logs one line with a time that was already measured, when timing is on. A line that a
// worker thread measured is written from the thread that owns the log, not from the worker.
inline void logTiming(const char *what, qint64 milliseconds)
{
    if (timingEnabled())
        qInfo().noquote() << QStringLiteral("[unified] %1: %2 ms").arg(QString::fromLatin1(what)).arg(milliseconds);
}

// A line with the time the scope took, when timing is on. `what` is a literal, so the
// strings are not built unless a line is actually written.
class Timing
{
public:
    explicit Timing(const char *what)
        : what(what)
    {
        if (timingEnabled())
            clock.start();
    }

    Timing(const Timing &) = delete;
    Timing &operator=(const Timing &) = delete;

    ~Timing()
    {
        if (clock.isValid())
            logTiming(what, clock.elapsed());
    }

private:
    const char *what;
    QElapsedTimer clock;
};

}

#endif // UNIFIED_LIBRARY_TIMING_H
