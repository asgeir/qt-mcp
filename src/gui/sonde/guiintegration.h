#pragma once

/// @file guiintegration.h
/// @brief Sonde::GuiIntegration and the Sonde::Gui window helpers.

#include <sonde/sonde_gui_export.h>

#include <QtCore/QJsonObject>
#include <QtCore/QList>
#include <QtCore/QMargins>
#include <QtCore/QModelIndex>
#include <QtCore/QObject>
#include <QtCore/QRectF>
#include <QtCore/QStringList>
#include <QtGui/QImage>

#include <memory>
#include <optional>

QT_BEGIN_NAMESPACE
class QAbstractItemModel;
class QWindow;
QT_END_NAMESPACE

namespace Sonde {

/// @brief What an integration knows about how one object may overflow, for layout_overflow.
struct OverflowFacts
{
    bool clips = false; ///< Its children are cut off at its bounds.
    QObject *scrolledContent = nullptr; ///< The child it scrolls, if it is a scrolling view.
    QMarginsF allowed; ///< How far it may extend past its parent by design, per side.
    QStringList causes; ///< What placed it, e.g. "anchors.bottomMargin: -12".
    bool decoration = false; ///< Looks like a decoration: no children, text or input.
};

/// @brief An open popup (menu, drop-down, tooltip) that belongs to an object, for layout_overflow.
struct OpenPopup
{
    QObject *popup = nullptr; ///< The popup.
    QObject *opener = nullptr; ///< The object it belongs to.
    QRectF rect; ///< Where it is, in global coordinates.
    QRectF bounds; ///< What it must stay inside, in global coordinates.
    QString boundsName; ///< What the bounds are, e.g. "the window" or "the screen".
    /// @brief The popup's own window, if it has one; nullptr if it is drawn in its
    ///        opener's window (so a screenshot of that window shows it).
    QWindow *window = nullptr;
};

/// @brief Hooks that let a UI toolkit built on QtGui (Qt Widgets, Qt Quick or
///        your own) tell the GUI tools how to grab, hit-test and locate its objects.
///
/// Every method has a "not handled" default, so an integration only
/// implements what it knows about. Integrations are consulted in registration
/// order until one handles a request.
class SONDE_GUI_EXPORT GuiIntegration
{
public:
    /// @brief Destroys the integration.
    virtual ~GuiIntegration();

    /// @brief Unique name; registering another integration with the same name replaces this one.
    virtual QString name() const = 0;

    /// @brief Renders the window's contents.
    /// @return The image, or std::nullopt to fall through to the next
    ///         integration and finally QScreen::grabWindow().
    virtual std::optional<QImage> grabWindow(QWindow *window)
    {
        Q_UNUSED(window);
        return std::nullopt;
    }

    /// @brief Where @p object is on screen.
    /// @param object The object to locate.
    /// @param window Receives the window that shows it.
    /// @param rect Receives its rectangle in window (logical) coordinates.
    /// @return Whether this integration handled the object and it is visible.
    virtual bool objectGeometry(QObject *object, QWindow **window, QRectF *rect)
    {
        Q_UNUSED(object);
        Q_UNUSED(window);
        Q_UNUSED(rect);
        return false;
    }

    /// @brief The object that represents a top-level window in the object
    ///        tree (e.g. its QWidget), or nullptr to use the QWindow itself.
    virtual QObject *objectForWindow(QWindow *window)
    {
        Q_UNUSED(window);
        return nullptr;
    }

    /// @brief Visual children of @p object if they differ from QObject::children(),
    ///        or std::nullopt if not handled.
    virtual std::optional<QObjectList> children(QObject *object)
    {
        Q_UNUSED(object);
        return std::nullopt;
    }

    /// @brief The deepest object at @p pos (window coordinates), or nullptr if not handled.
    virtual QObject *objectAt(QWindow *window, const QPointF &pos)
    {
        Q_UNUSED(window);
        Q_UNUSED(pos);
        return nullptr;
    }
    /// @brief The item model @p object shows (it is a view, combo box, ...), or nullptr if not handled.
    virtual QAbstractItemModel *model(QObject *object)
    {
        Q_UNUSED(object);
        return nullptr;
    }
    /// @brief Where cell @p index of view @p view is on screen.
    /// @param view The view showing the cell's model.
    /// @param index The cell.
    /// @param scroll Whether to scroll the view so the cell is visible first.
    /// @param window Receives the window that shows it.
    /// @param rect Receives the cell's rectangle in window (logical) coordinates.
    /// @return Whether this integration handled the view and the cell is shown.
    virtual bool cellGeometry(QObject *view, const QModelIndex &index, bool scroll,
                              QWindow **window, QRectF *rect)
    {
        Q_UNUSED(view);
        Q_UNUSED(index);
        Q_UNUSED(scroll);
        Q_UNUSED(window);
        Q_UNUSED(rect);
        return false;
    }
    /// @brief Layout facts about @p object for layout_explain (size hints, policies,
    ///        margins, clipping, ...), or std::nullopt if not handled.
    virtual std::optional<QJsonObject> layoutInfo(QObject *object)
    {
        Q_UNUSED(object);
        return std::nullopt;
    }
    /// @brief What this integration knows about how @p object may overflow,
    ///        or std::nullopt if not handled.
    virtual std::optional<OverflowFacts> overflowFacts(QObject *object)
    {
        Q_UNUSED(object);
        return std::nullopt;
    }
    /// @brief The open popups that belong to @p root or an object below it.
    ///        Every integration is asked, and the lists are joined.
    virtual QList<OpenPopup> openPopups(QObject *root)
    {
        Q_UNUSED(root);
        return { };
    }
    /// @brief The views in @p window still scrolling on their own: a flick, kinetic
    ///        scrolling, or an animated wheel scroll. Every integration is asked.
    ///
    /// A press on a moving view stops it instead of reaching what is under it,
    /// so the input tools wait for these to stop before they reply.
    virtual QObjectList movingViews(QWindow *window)
    {
        Q_UNUSED(window);
        return { };
    }
    /// @brief Fields this integration adds to app_info's answer, such as the state of a
    ///        feature it provides. Every integration is asked.
    virtual QJsonObject appInfo() { return { }; }
};

/// @brief Window lookup, grabbing and geometry, dispatched to the registered
///        GuiIntegration objects. Use from the GUI thread.
namespace Gui {

/// @brief Registers @p integration, replacing one with the same name().
SONDE_GUI_EXPORT void registerIntegration(std::unique_ptr<GuiIntegration> integration);

/// @brief Finds a window.
///
/// An empty spec picks the focus window, then a modal window, then the first
/// visible normal window. Otherwise the spec may be a window id ("@0x..."),
/// an exact or partial title (case-insensitive), an objectName, or an object
/// spec for anything inside a window.
/// @param spec What to look for.
/// @param errorMessage Receives why nothing matched, listing the visible windows (optional).
/// @return The window, or nullptr.
SONDE_GUI_EXPORT QWindow *findWindow(const QString &spec, QString *errorMessage = nullptr);
/// @brief All visible top-level windows.
SONDE_GUI_EXPORT QList<QWindow *> visibleWindows();

/// @brief Where @p object is on screen (see GuiIntegration::objectGeometry()).
///        A QWindow is its own window with its full rectangle.
SONDE_GUI_EXPORT bool objectGeometry(QObject *object, QWindow **window, QRectF *rect);
/// @brief The object representing @p window in the object tree, or nullptr for the window itself.
SONDE_GUI_EXPORT QObject *objectForWindow(QWindow *window);
/// @brief The deepest object at @p pos in @p window, or nullptr.
SONDE_GUI_EXPORT QObject *objectAt(QWindow *window, const QPointF &pos);
/// @brief Renders @p window (device pixels).
/// @return The image, or a null image with @p errorMessage set.
SONDE_GUI_EXPORT QImage grabWindow(QWindow *window, QString *errorMessage = nullptr);
/// @brief One-line summary: `@id Class "Title"`.
SONDE_GUI_EXPORT QString describeWindow(QWindow *window);
/// @brief The item model @p object is or shows: the object itself if it is a model,
///        else what an integration reports, else its "model" property; nullptr if none.
SONDE_GUI_EXPORT QAbstractItemModel *modelFor(QObject *object);
/// @brief Where cell @p index of @p view is (see GuiIntegration::cellGeometry()).
SONDE_GUI_EXPORT bool cellGeometry(QObject *view, const QModelIndex &index, bool scroll,
                                   QWindow **window, QRectF *rect);
/// @brief Layout facts about @p object (see GuiIntegration::layoutInfo()), or std::nullopt.
SONDE_GUI_EXPORT std::optional<QJsonObject> layoutInfo(QObject *object);
/// @brief Overflow facts about @p object (see GuiIntegration::overflowFacts()); empty if none.
SONDE_GUI_EXPORT OverflowFacts overflowFacts(QObject *object);
/// @brief The open popups below @p root, from every integration (see GuiIntegration::openPopups()).
SONDE_GUI_EXPORT QList<OpenPopup> openPopups(QObject *root);
/// @brief The views in @p window still scrolling, from every integration
///        (see GuiIntegration::movingViews()).
SONDE_GUI_EXPORT QObjectList movingViews(QWindow *window);
/// @brief The fields every integration adds to app_info (see GuiIntegration::appInfo()).
SONDE_GUI_EXPORT QJsonObject appInfo();

} // namespace Gui
} // namespace Sonde
