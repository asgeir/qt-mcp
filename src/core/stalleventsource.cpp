/// @file stalleventsource.cpp
/// @brief QtMcp::StallEventSource.

#include <qtmcp/stalleventsource.h>

namespace QtMcp {

namespace {

/// @brief Interval of the tick.
constexpr int kTickMs = 100;

} // namespace

StallEventSource::StallEventSource(int thresholdMs, QObject *parent)
    : EventSource(QStringLiteral("stalls"), parent)
    , m_threshold(qMax(1, thresholdMs))
{
    setDescription(QStringLiteral("times the main thread was blocked for more than %1 ms").arg(m_threshold));
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &StallEventSource::tick);
    m_timer.start(kTickMs);
    m_since.start();
}

void StallEventSource::tick()
{
    const qint64 late = m_since.restart() - kTickMs;
    if (late > m_threshold) {
        emitEvent(LogLevel::Warning, QStringLiteral("The main thread was blocked for about %1 ms").arg(late),
                  QString(), {{QStringLiteral("blockedMs"), late}});
    }
}

} // namespace QtMcp
