/// @file clickpoint.cpp
/// @brief Where to click an object whose centre a click would miss (see clickpoint_p.h).

#include "clickpoint_p.h"

#include <QtCore/QList>
#include <QtCore/QMutex>

namespace Sonde::ClickPoint {

namespace {

/// @brief The resolvers, and their lock: integrations register them, tools read them.
struct Resolvers
{
    QMutex mutex; ///< Guards list.
    QList<Resolver> list; ///< In the order added.
};

/// @brief The one set of resolvers.
Resolvers &resolvers()
{
    static Resolvers r;
    return r;
}

} // namespace

void addResolver(Resolver resolver)
{
    const QMutexLocker lock(&resolvers().mutex);
    resolvers().list.append(std::move(resolver));
}

std::optional<QPointF> forObject(QObject *object)
{
    QList<Resolver> list;
    {
        const QMutexLocker lock(&resolvers().mutex);
        list = resolvers().list;
    }
    for (const Resolver &r : std::as_const(list)) {
        if (auto point = r(object))
            return point;
    }
    return std::nullopt;
}

} // namespace Sonde::ClickPoint
