/// @file stalleventsource.cpp
/// @brief Sonde::StallEventSource.

#include <sonde/stalleventsource.h>

#include <QtCore/QElapsedTimer>
#include <QtCore/QTimer>

namespace Sonde {

namespace {

/// @brief Interval of the tick.
constexpr std::chrono::milliseconds kTick{ 100 };

} // namespace

/// @brief StallEventSource's private part.
class StallEventSourcePrivate
{
public:
    std::chrono::milliseconds threshold{ 1 }; ///< Smallest stall reported.
    QTimer timer; ///< The 100 ms tick.
    QElapsedTimer since; ///< Time since the previous tick.
    std::function<bool()> inBackground; ///< Optional: whether the application is in the background.
};

StallEventSource::StallEventSource(std::chrono::milliseconds threshold, QObject *parent)
    : EventSource(QStringLiteral("stalls"),
                  QStringLiteral("times the main thread was blocked for more than %1 ms")
                          .arg(qMax(std::chrono::milliseconds(1), threshold).count()),
                  parent),
      d(new StallEventSourcePrivate)
{
    d->threshold = qMax(std::chrono::milliseconds(1), threshold);
    d->timer.setTimerType(Qt::PreciseTimer);
    connect(&d->timer, &QTimer::timeout, this, [this] {
        const auto late = std::chrono::milliseconds(d->since.restart()) - kTick;
        if (late <= d->threshold)
            return;
        const bool background = d->inBackground && d->inBackground();
        QString message =
                QStringLiteral("The main thread was blocked for about %1 ms").arg(late.count());
        if (background) {
            message += QStringLiteral(
                    " while the application was in the background, where the system may delay "
                    "its timers (App Nap, timer coalescing); this may not be a real block");
        }
        emitEvent(background ? LogLevel::Info : LogLevel::Warning, message, QString(),
                  { { QStringLiteral("blockedMs"), static_cast<qint64>(late.count()) },
                    { QStringLiteral("background"), background } });
    });
    d->timer.start(kTick);
    d->since.start();
}

StallEventSource::~StallEventSource() = default;

std::chrono::milliseconds StallEventSource::threshold() const
{
    return d->threshold;
}

void StallEventSource::setBackgroundCheck(std::function<bool()> inBackground)
{
    d->inBackground = std::move(inBackground);
}

} // namespace Sonde
