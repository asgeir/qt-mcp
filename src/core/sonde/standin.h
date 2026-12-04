#pragma once

/// @file standin.h
/// @brief Stand-ins: QObjects that Sonde keeps for things that aren't QObjects, such as
///        Graphics View items or the parts an item paints, so every tool can see them
///        (design 0052).

#include <sonde/sonde_core_export.h>

#include <QtCore/QObject>
#include <QtCore/QRectF>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantMap>

#include <functional>
#include <optional>

namespace Sonde {

/// @brief What a stand-in shows of the thing it stands for.
///
/// Nothing here needs RTTI or exceptions: an application that builds without either can
/// use it as it is.
struct StandInFacts
{
    QString className; ///< Its class, as describe() prints it and specs match it.
    QStringList bases; ///< Classes it derives from, which specs match too.
    QString objectName; ///< Its name, if it has one.
    /// @brief Its properties, read each time the tree is walked; may be empty.
    std::function<QVariantMap()> properties;
    /// @brief Writes property @p name: @return whether it could; empty if nothing is
    ///        writable. object_set calls it.
    std::function<bool(const QString &name, const QVariant &value)> setProperty;
    /// @brief Where it is drawn, in its parent's coordinates (the parent being what the
    ///        children provider was asked about); empty if it isn't drawn, or the integration
    ///        that made it knows where it is.
    std::function<QRectF()> rect;
};

namespace ObjectTree {

/// @brief The stand-in for the thing @p key below @p parent: the same object each time it
///        is asked for while that thing lives, with @p facts. Call it from a children
///        provider (addChildrenProvider()), which returns the stand-ins among the children
///        of @p parent.
///
/// A stand-in's children are what every children provider gives for it, taken together, so
/// Sonde's own stand-ins can have the application's below them.
///
/// A stand-in is owned by Sonde, not by @p parent: the application's own findChildren()
/// doesn't see it. When the children of @p parent no longer include it, or @p parent is
/// destroyed, it is deleted, and its id is no longer found.
/// @param parent The object the children provider was asked about.
/// @param key What identifies the thing below @p parent: a pointer, an index, an id.
/// @param facts What the stand-in shows; its properties are read now.
/// @since 1.6
SONDE_CORE_EXPORT QObject *standIn(QObject *parent, quintptr key, const StandInFacts &facts);

/// @brief Whether @p object is a stand-in.
/// @since 1.6
SONDE_CORE_EXPORT bool isStandIn(const QObject *object);

/// @brief The key @p object was made for, if it is a stand-in (see standIn()).
/// @since 1.6
SONDE_CORE_EXPORT std::optional<quintptr> standInKey(const QObject *object);

/// @brief The rectangle of stand-in @p object in its parent's coordinates, if its facts
///        give one.
/// @since 1.6
SONDE_CORE_EXPORT std::optional<QRectF> standInRect(const QObject *object);

/// @brief The class stand-in @p object shows, then its bases; empty if it isn't a stand-in.
/// @since 1.6
SONDE_CORE_EXPORT QStringList standInClasses(const QObject *object);

/// @brief The object @p object stands below: what the children provider was asked about.
/// @since 1.6
SONDE_CORE_EXPORT QObject *standInParent(const QObject *object);

} // namespace ObjectTree

} // namespace Sonde
