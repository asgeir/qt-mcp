#pragma once

/// @file stalleventsource_p.h
/// @brief Private: StallEventSource's private part, which the server reaches to switch its
///        stack samples on and off (design 0016).

#include <sonde/stalleventsource.h>

#include "stacksampler_p.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QTimer>

#include <memory>

namespace Sonde {

/// @brief StallEventSource's private part.
class StallEventSourcePrivate
{
public:
    /// @brief The private part of @p source.
    static StallEventSourcePrivate *get(StallEventSource *source) { return source->d.get(); }

    /// @brief Starts sampling this source's thread during stalls; call it on that thread.
    ///        Returns why it can't, or an empty string.
    QString startSampling();
    /// @brief Stops sampling.
    void stopSampling();

    std::chrono::milliseconds threshold{ 1 }; ///< Smallest stall reported.
    QTimer timer; ///< The 100 ms tick.
    QElapsedTimer since; ///< Time since the previous tick.
    std::function<bool()> inBackground; ///< Optional: whether the application is in the background.
    /// @brief Samples the stack during stalls while the server says so; shared with the
    ///        server's app_status and app_stall_arm, which may run on another thread.
    std::shared_ptr<Detail::StackSampler> sampler;
};

} // namespace Sonde
