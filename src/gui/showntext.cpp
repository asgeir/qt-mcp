/// @file showntext.cpp
/// @brief Where an object draws text (see showntext_p.h).

#include "showntext_p.h"

#include <QtCore/QList>
#include <QtCore/QMutex>

namespace Sonde::ShownText {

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

std::optional<QRectF> forObject(QObject *object)
{
    QList<Resolver> list;
    {
        const QMutexLocker lock(&resolvers().mutex);
        list = resolvers().list;
    }
    for (const Resolver &r : std::as_const(list)) {
        if (auto rect = r(object))
            return rect;
    }
    return std::nullopt;
}

} // namespace Sonde::ShownText
