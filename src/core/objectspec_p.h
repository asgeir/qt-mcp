#pragma once

/// @file objectspec_p.h
/// @brief Private: an object spec made from an object, the other way from
///        ObjectTree::find(), for recording (design 0035).

#include <sonde/global.h>

#include <QtCore/QString>

QT_BEGIN_NAMESPACE
class QObject;
QT_END_NAMESPACE

namespace Sonde::ObjectTree {

/// @brief The shortest spec that finds @p object and no other, from what survives a
///        restart: `#objectName`, `Class#objectName`, `Class[text=...]` (or `title`,
///        `placeholderText`, `accessibleName`), or a path below the nearest ancestor
///        that has one of those. Never an `@0x` id. Empty if there is none.
SONDE_CORE_EXPORT QString uniqueSpecFor(const QObject *object);

/// @brief The parent @p object is shown under in the tree: a Qt Quick item's visual
///        parent, else its QObject parent.
SONDE_CORE_EXPORT QObject *treeParent(const QObject *object);

} // namespace Sonde::ObjectTree
