/// @file stalleventsource.cpp
/// @brief Sonde::StallEventSource.

#include <sonde/stalleventsource.h>

#include "stackcapture_p.h"
#include "stalleventsource_p.h"

namespace Sonde {

namespace {

/// @brief Interval of the tick.
constexpr std::chrono::milliseconds kTick = Detail::StackSampler::kTick;

} // namespace

QString StallEventSourcePrivate::startSampling()
{
    if (sampler && sampler->isRunning())
        return { };
    Detail::StackSampler::Settings settings;
    settings.threshold = threshold;
    auto s = std::make_shared<Detail::StackSampler>(settings);
    if (const QString why = s->start(); !why.isEmpty())
        return why;
    sampler = std::move(s);
    return { };
}

void StallEventSourcePrivate::stopSampling()
{
    if (sampler)
        sampler->stop();
    sampler.reset();
}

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
        const std::shared_ptr<Detail::StackSampler> sampler = d->sampler;
        if (sampler)
            sampler->tick();
        // While armed, shorter stalls than the threshold count too (app_stall_arm).
        const auto reportAbove = sampler ? sampler->effectiveThreshold() : d->threshold;
        if (late <= reportAbove)
            return;
        const bool background = d->inBackground && d->inBackground();
        QString message =
                QStringLiteral("The main thread was blocked for about %1 ms").arg(late.count());
        if (background) {
            message += QStringLiteral(
                    " while the application was in the background, where the system may delay "
                    "its timers (App Nap, timer coalescing); this may not be a real block");
        }
        QJsonObject data{ { QStringLiteral("blockedMs"), static_cast<qint64>(late.count()) },
                          { QStringLiteral("background"), background } };
        if (sampler) {
            const Detail::StackSampler::Stall stall = sampler->takeEndedStall();
            if (!stall.isEmpty()) {
                message += QStringLiteral("; %1 stack sample(s):\n").arg(stall.samples.size())
                        + Detail::formatSamples(stall.samples, stall.modules);
                data.insert(QStringLiteral("samples"), stall.samples);
                data.insert(QStringLiteral("modules"), stall.modules);
            }
        }
        emitEvent(background ? LogLevel::Info : LogLevel::Warning, message, QString(), data);
    });
    d->timer.start(kTick);
    d->since.start();
}

StallEventSource::~StallEventSource()
{
    d->stopSampling();
}

std::chrono::milliseconds StallEventSource::threshold() const
{
    return d->threshold;
}

void StallEventSource::setBackgroundCheck(std::function<bool()> inBackground)
{
    d->inBackground = std::move(inBackground);
}

} // namespace Sonde
