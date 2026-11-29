/// @file quickintegration.cpp
/// @brief GuiIntegration for Qt Quick.

#include <qtmcp/guiintegration.h>
#include <qtmcp/quickintegration.h>

#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>

namespace QtMcp {

namespace {

/// Topmost visible item containing `scenePos`, depth first in paint order.
QQuickItem *deepestItemAt(QQuickItem *item, const QPointF &scenePos)
{
    if (!item->isVisible() || item->opacity() <= 0)
        return nullptr;
    const auto kids = item->childItems();
    for (auto it = kids.crbegin(); it != kids.crend(); ++it) {
        if (QQuickItem *hit = deepestItemAt(*it, scenePos))
            return hit;
    }
    const QPointF local = item->mapFromScene(scenePos);
    if (item->contains(local) && item->width() > 0 && item->height() > 0)
        return item;
    return nullptr;
}

/// @brief GuiIntegration for QQuickWindow and QQuickItem.
class QuickIntegration : public GuiIntegration
{
public:
    QString name() const override { return QStringLiteral("quick"); }

    std::optional<QImage> grabWindow(QWindow *window) override
    {
        auto *qw = qobject_cast<QQuickWindow *>(window);
        if (!qw)
            return std::nullopt;
        return qw->grabWindow();
    }

    bool objectGeometry(QObject *object, QWindow **window, QRectF *rect) override
    {
        const auto *item = qobject_cast<QQuickItem *>(object);
        if (!item || !item->window() || !item->isVisible())
            return false;
        *window = item->window();
        *rect = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
        return true;
    }

    std::optional<QObjectList> children(QObject *object) override
    {
        if (const auto *qw = qobject_cast<QQuickWindow *>(object)) {
            QObjectList list{qw->contentItem()};
            return list;
        }
        if (const auto *item = qobject_cast<QQuickItem *>(object)) {
            QObjectList list;
            const auto kids = item->childItems();
            for (QQuickItem *k : kids)
                list << k;
            return list;
        }
        return std::nullopt;
    }

    QObject *objectAt(QWindow *window, const QPointF &pos) override
    {
        auto *qw = qobject_cast<QQuickWindow *>(window);
        if (!qw)
            return nullptr;
        QQuickItem *hit = deepestItemAt(qw->contentItem(), pos);
        return hit ? static_cast<QObject *>(hit) : qw;
    }
};

} // namespace

void installQuickIntegration()
{
    Gui::registerIntegration(std::make_unique<QuickIntegration>());
}

} // namespace QtMcp
