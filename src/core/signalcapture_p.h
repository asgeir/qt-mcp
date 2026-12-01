#pragma once

/// @file signalcapture_p.h
/// @brief Shared by signal_watch and signal_trace_start: capturing a signal's
///        arguments, and installing the trace tools.

#include <QtCore/QJsonArray>
#include <QtCore/QMetaMethod>
#include <QtCore/QStringList>
#include <QtCore/QVariantList>

namespace Sonde {

class EventSource;
class Server;

/// @brief Capturing the arguments of a signal emission.
namespace SignalCapture {

/// @brief Copies the arguments of an emission of @p signal, which are argv[1..n].
///
/// Called on the emitting thread, while the arguments are valid. QObject
/// pointers are kept as QPointer<QObject>: by the time they are described, on
/// the main thread, the object may be gone. destroyed(QObject*)'s argument, the
/// object whose destructor is running, is kept as its id only.
QVariantList arguments(const QMetaMethod &signal, void *const *argv);

/// @brief Converts what arguments() captured to JSON; @p texts receives each one as text.
QJsonArray toJson(const QVariantList &args, QStringList *texts);

/// @brief Set while this thread records an emission, so the signals that
///        recording emits (the event machinery's own) aren't recorded in turn.
bool &recording();

/// @brief Sets recording() for its lifetime, if it wasn't set already.
class Guard
{
public:
    /// @brief Takes the flag; check active() before recording.
    Guard() : m_active(!recording()) { recording() = true; }
    /// @brief Gives the flag back, if this guard took it.
    ~Guard()
    {
        if (m_active)
            recording() = false;
    }
    Q_DISABLE_COPY_MOVE(Guard)

    /// @brief Whether this guard took the flag (false: already recording, so don't).
    bool active() const { return m_active; }

private:
    bool m_active; ///< Whether this guard set the flag.
};

} // namespace SignalCapture

/// @brief Registers signal_trace_start and signal_trace_stop, which report to @p events.
///        Called by installSignalTools().
void installSignalTraceTools(Server &server, EventSource *events);

} // namespace Sonde
