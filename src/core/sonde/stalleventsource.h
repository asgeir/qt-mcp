#pragma once

/// @file stalleventsource.h
/// @brief Sonde::StallEventSource: events when the main thread was blocked.

#include <sonde/eventsource.h>

#include <QtCore/QElapsedTimer>
#include <QtCore/QTimer>

#include <functional>

namespace Sonde {

/// @brief Reports when the event loop of its thread was blocked, as events from source "stalls".
///
/// A timer ticks every 100 ms and measures how late each tick is. A tick more
/// than the threshold late means the thread did something else for that long
/// (a long computation, blocking I/O, a synchronous network call), or the
/// process was paused (in a debugger, or by the system). The event is emitted
/// once the thread is back, since nothing can be reported while it is
/// blocked; while it is blocked, Sonde itself can't answer either. So this is
/// the evidence afterwards that the UI froze, and for how long:
///
///     warning stalls: The main thread was blocked for about 1840 ms {"blockedMs": 1840}
///
/// installStandardTools() adds one with the default threshold.
class SONDE_CORE_EXPORT StallEventSource : public EventSource
{
    Q_OBJECT
public:
    /// @brief Starts watching the current thread; stalls longer than @p thresholdMs are reported.
    explicit StallEventSource(int thresholdMs = 250, QObject *parent = nullptr);

    /// @brief The threshold in milliseconds.
    int threshold() const { return m_threshold; }

    /// @brief Sets a check for "the application is in the background". Stalls seen
    ///        while it returns true are reported at info level, with a note: the
    ///        system may delay a background application's timers on purpose (macOS
    ///        App Nap, timer coalescing), which looks like a block but isn't one.
    ///        installStandardTools() sets one from QGuiApplication::applicationState().
    void setBackgroundCheck(std::function<bool()> inBackground)
    {
        m_inBackground = std::move(inBackground);
    }

private:
    /// @brief Checks how late the tick that just fired is.
    void tick();

    int m_threshold; ///< Smallest stall reported, in ms.
    QTimer m_timer; ///< The 100 ms tick.
    QElapsedTimer m_since; ///< Time since the previous tick.
    std::function<bool()>
            m_inBackground; ///< Optional: whether the application is in the background.
};

} // namespace Sonde
