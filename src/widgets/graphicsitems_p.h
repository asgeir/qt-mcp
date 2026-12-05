#pragma once

/// @file graphicsitems_p.h
/// @brief Private: Graphics View items in the tree, as stand-ins for those that aren't
///        QObjects (design 0052).

#include <sonde/expected.h>
#include <sonde/guiintegration.h>

#include <QtCore/QObject>
#include <QtCore/QPointF>
#include <QtCore/QRectF>
#include <QtCore/QString>

#include <optional>

class QGraphicsItem;
class QGraphicsView;
class QWidget;

namespace Sonde::Graphics {

/// @brief Adds the children provider that puts a view's items under it.
void install();

/// @brief The object the tree shows for @p item in @p view: the item itself if it is a
///        QGraphicsObject, otherwise its stand-in (made if need be, with its parents').
QObject *objectFor(QGraphicsView *view, QGraphicsItem *item);

/// @brief An item and the view it is shown in.
struct ItemInView
{
    QGraphicsView *view = nullptr; ///< The view.
    QGraphicsItem *item = nullptr; ///< The item, still in the view's scene.
};

/// @brief The item @p object is (a QGraphicsObject) or stands for, and its view; nothing if it
///        is neither, or the item is gone.
std::optional<ItemInView> itemOf(QObject *object);

/// @brief Where an item is drawn: a rectangle in its view's viewport, or why it isn't drawn.
struct InViewport
{
    QWidget *viewport = nullptr; ///< The view's viewport; nullptr if it isn't drawn.
    QRectF rect; ///< In the viewport's coordinates.
    QString why; ///< With no viewport: why.
};

/// @brief Where @p object is drawn, if it is an item, or a stand-in an application made below
///        one; nothing if it is neither.
std::optional<InViewport> viewportGeometry(QObject *object);

/// @brief The objects of the items under @p viewportPos in @p view, topmost first, and below
///        the topmost the deepest application stand-in under the point (design 0052).
QObjectList objectsAt(QGraphicsView *view, const QPointF &viewportPos);

/// @brief The objects of the items under @p viewportPos in @p view that accept hover events,
///        topmost first (design 0053).
QObjectList hoverAt(QGraphicsView *view, const QPointF &viewportPos);

/// @brief Where focus goes below @p focus: a view's scene focus item, or the focus widget of
///        a proxy item's widget (design 0053); nothing if neither.
std::optional<FocusStep> focusBelow(QObject *focus);

} // namespace Sonde::Graphics
