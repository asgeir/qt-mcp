/// @file widgetsintegration.cpp
/// @brief GuiIntegration for Qt Widgets.

#include <qtmcp/guiintegration.h>
#include <qtmcp/widgetsintegration.h>

#include <QtGui/QWindow>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>

namespace QtMcp {

namespace {

/// @brief The top-level widget shown in @p window, or nullptr.
QWidget *widgetForWindow(const QWindow *window)
{
    if (!window)
        return nullptr;
    const auto tops = QApplication::topLevelWidgets();
    for (QWidget *w : tops) {
        if (w->windowHandle() == window)
            return w;
    }
    return nullptr;
}

/// @brief GuiIntegration for QWidget-based windows.
class WidgetsIntegration : public GuiIntegration
{
public:
    QString name() const override { return QStringLiteral("widgets"); }

    std::optional<QImage> grabWindow(QWindow *window) override
    {
        QWidget *w = widgetForWindow(window);
        if (!w)
            return std::nullopt;
        return w->grab().toImage();
    }

    bool objectGeometry(QObject *object, QWindow **window, QRectF *rect) override
    {
        const auto *w = qobject_cast<QWidget *>(object);
        if (!w)
            return false;
        const QWidget *top = w->window();
        QWindow *handle = top->windowHandle();
        if (!handle || !w->isVisible())
            return false;
        *window = handle;
        *rect = QRectF(QPointF(w->mapTo(top, QPoint(0, 0))), QSizeF(w->size()));
        return true;
    }

    QObject *objectForWindow(QWindow *window) override { return widgetForWindow(window); }

    QObject *objectAt(QWindow *window, const QPointF &pos) override
    {
        QWidget *top = widgetForWindow(window);
        if (!top)
            return nullptr;
        QWidget *child = top->childAt(pos.toPoint());
        return child ? child : top;
    }
};

} // namespace

void installWidgetsIntegration()
{
    Gui::registerIntegration(std::make_unique<WidgetsIntegration>());
}

} // namespace QtMcp
