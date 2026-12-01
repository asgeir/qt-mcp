/// @file guiintegration.cpp
/// @brief GuiIntegration registry and the Gui window helpers.

#include <sonde/guiintegration.h>
#include <sonde/objecttree.h>

#include <QtCore/QAbstractItemModel>
#include <QtGui/QGuiApplication>
#include <QtGui/QPixmap>
#include <QtGui/QScreen>
#include <QtGui/QWindow>

#include <algorithm>
#include <vector>

namespace Sonde {

GuiIntegration::~GuiIntegration() = default;

namespace Gui {

namespace {

/// @brief The registered integrations, in registration order.
std::vector<std::unique_ptr<GuiIntegration>> &integrations()
{
    static std::vector<std::unique_ptr<GuiIntegration>> list;
    return list;
}

/// @brief Whether @p w is an ordinary window (not a popup, tooltip, ...).
bool isNormalWindow(const QWindow *w)
{
    const Qt::WindowType type = w->type();
    return type == Qt::Window || type == Qt::Dialog || type == Qt::Sheet || type == Qt::Tool;
}

/// @brief Registers the GUI roots/children providers with ObjectTree once.
void ensureObjectTreeProviders()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    ObjectTree::addRootsProvider(QStringLiteral("gui"), [] {
        QObjectList roots;
        for (QWindow *w : QGuiApplication::topLevelWindows()) {
            QObject *o = objectForWindow(w);
            roots << (o ? o : static_cast<QObject *>(w));
        }
        return roots;
    });
    ObjectTree::addChildrenProvider(QStringLiteral("gui"),
                                    [](QObject *o) -> std::optional<QObjectList> {
                                        for (const auto &i : integrations()) {
                                            if (auto c = i->children(o))
                                                return c;
                                        }
                                        return std::nullopt;
                                    });
}

} // namespace

void registerIntegration(std::unique_ptr<GuiIntegration> integration)
{
    ensureObjectTreeProviders();
    auto &list = integrations();
    for (auto &existing : list) {
        if (existing->name() == integration->name()) {
            existing = std::move(integration);
            return;
        }
    }
    list.push_back(std::move(integration));
}

QList<QWindow *> visibleWindows()
{
    ensureObjectTreeProviders();
    QList<QWindow *> list;
    for (QWindow *w : QGuiApplication::topLevelWindows()) {
        if (w->isVisible())
            list << w;
    }
    return list;
}

QObject *objectForWindow(QWindow *window)
{
    for (const auto &i : integrations()) {
        if (QObject *o = i->objectForWindow(window))
            return o;
    }
    return nullptr;
}

bool objectGeometry(QObject *object, QWindow **window, QRectF *rect)
{
    for (const auto &i : integrations()) {
        if (i->objectGeometry(object, window, rect))
            return true;
    }
    if (auto *w = qobject_cast<QWindow *>(object)) {
        *window = w;
        *rect = QRectF(QPointF(0, 0), QSizeF(w->size()));
        return true;
    }
    return false;
}

QObject *objectAt(QWindow *window, const QPointF &pos)
{
    for (const auto &i : integrations()) {
        if (QObject *o = i->objectAt(window, pos))
            return o;
    }
    return nullptr;
}

QImage grabWindow(QWindow *window, QString *errorMessage)
{
    for (const auto &i : integrations()) {
        if (auto img = i->grabWindow(window)) {
            if (!img->isNull())
                return *img;
        }
    }
    // Generic fallback: ask the platform. This may need screen-recording
    // permission (macOS) and does not work for occluded windows everywhere.
    if (QScreen *screen = window->screen()) {
        const QPixmap pm = screen->grabWindow(window->winId());
        if (!pm.isNull())
            return pm.toImage();
    }
    if (errorMessage) {
        *errorMessage =
                QStringLiteral("Could not grab %1 (no integration handles this window type and "
                               "the platform grab failed)")
                        .arg(describeWindow(window));
    }
    return { };
}

QString describeWindow(QWindow *w)
{
    const QObject *o = objectForWindow(w);
    QString s = ObjectTree::idFor(w) + QLatin1Char(' ')
            + QString::fromLatin1((o ? o : w)->metaObject()->className());
    if (!w->title().isEmpty())
        s += QStringLiteral(" \"%1\"").arg(w->title());
    return s;
}

namespace {

/// @brief The window to use when none is named: focus window, modal window,
///        first visible normal window, or any visible window.
QWindow *defaultWindow(const QList<QWindow *> &visible)
{
    // Windows a client opened with ui_open_qml are never the default target.
    QWindow *focus = QGuiApplication::focusWindow();
    if (focus && focus->property("sondeCreatedWindow").toBool() && focus->transientParent())
        focus = focus->transientParent();
    if (focus)
        return focus;
    if (QWindow *w = QGuiApplication::modalWindow())
        return w;
    const auto normal = std::find_if(visible.cbegin(), visible.cend(), [](const QWindow *w) {
        return isNormalWindow(w) && !w->property("sondeCreatedWindow").toBool();
    });
    if (normal != visible.cend())
        return *normal;
    return visible.isEmpty() ? nullptr : visible.constFirst();
}

/// @brief The first of @p windows for which @p matches is true, or nullptr.
template <typename Predicate>
QWindow *firstWindow(const QList<QWindow *> &windows, Predicate matches)
{
    const auto it = std::find_if(windows.cbegin(), windows.cend(), matches);
    return it == windows.cend() ? nullptr : *it;
}

/// @brief A window named by id, exact title, objectName or partial title (in that order).
QWindow *windowByName(const QString &s, const QList<QWindow *> &visible)
{
    if (s.startsWith(QLatin1Char('@'))) {
        return firstWindow(QGuiApplication::allWindows(),
                           [&s](const QWindow *w) { return ObjectTree::idFor(w) == s; });
    }
    if (QWindow *w = firstWindow(visible, [&s](const QWindow *c) {
            return c->title().compare(s, Qt::CaseInsensitive) == 0;
        }))
        return w;
    if (QWindow *w = firstWindow(visible, [&s](QWindow *c) {
            const QObject *o = objectForWindow(c);
            return c->objectName() == s || (o && o->objectName() == s);
        }))
        return w;
    return firstWindow(visible, [&s](const QWindow *w) {
        return w->title().contains(s, Qt::CaseInsensitive);
    });
}

/// @brief The window that shows the object named by object spec @p s, or nullptr with @p error set.
QWindow *windowOfObject(const QString &s, QString *error)
{
    QObject *o = ObjectTree::find(s, error);
    if (!o)
        return nullptr;
    QWindow *window = nullptr;
    QRectF rect;
    if (objectGeometry(o, &window, &rect) && window)
        return window;
    *error = QStringLiteral("%1 is not inside a visible window").arg(ObjectTree::describe(o));
    return nullptr;
}

} // namespace

QWindow *findWindow(const QString &spec, QString *errorMessage)
{
    ensureObjectTreeProviders();
    const QString s = spec.trimmed();
    const QList<QWindow *> visible = visibleWindows();

    if (s.isEmpty()) {
        QWindow *w = defaultWindow(visible);
        if (!w && errorMessage)
            *errorMessage = QStringLiteral("The application has no visible windows");
        return w;
    }
    if (QWindow *w = windowByName(s, visible))
        return w;
    QString error;
    if (QWindow *w = windowOfObject(s, &error))
        return w;
    if (errorMessage) {
        QStringList names;
        for (QWindow *w : visible)
            names << describeWindow(w);
        *errorMessage = QStringLiteral("No window matches '%1' (%2). Visible windows: %3")
                                .arg(s, error,
                                     names.isEmpty() ? QStringLiteral("none")
                                                     : names.join(QStringLiteral("; ")));
    }
    return nullptr;
}

QAbstractItemModel *modelFor(QObject *object)
{
    if (!object)
        return nullptr;
    if (auto *m = qobject_cast<QAbstractItemModel *>(object))
        return m;
    for (const auto &i : integrations()) {
        if (QAbstractItemModel *m = i->model(object))
            return m;
    }
    return qobject_cast<QAbstractItemModel *>(object->property("model").value<QObject *>());
}

bool cellGeometry(QObject *view, const QModelIndex &index, bool scroll, QWindow **window,
                  QRectF *rect)
{
    for (const auto &i : integrations()) {
        if (i->cellGeometry(view, index, scroll, window, rect))
            return true;
    }
    return false;
}

std::optional<QJsonObject> layoutInfo(QObject *object)
{
    for (const auto &i : integrations()) {
        if (auto info = i->layoutInfo(object))
            return info;
    }
    return std::nullopt;
}

OverflowFacts overflowFacts(QObject *object)
{
    for (const auto &i : integrations()) {
        if (auto facts = i->overflowFacts(object))
            return *facts;
    }
    return { };
}

QList<OpenPopup> openPopups(QObject *root)
{
    QList<OpenPopup> all;
    for (const auto &i : integrations())
        all << i->openPopups(root);
    return all;
}

QObjectList movingViews(QWindow *window)
{
    QObjectList all;
    for (const auto &i : integrations())
        all << i->movingViews(window);
    return all;
}

QJsonObject appInfo()
{
    QJsonObject all;
    for (const auto &i : integrations()) {
        const QJsonObject fields = i->appInfo();
        for (auto it = fields.begin(); it != fields.end(); ++it)
            all.insert(it.key(), it.value());
    }
    return all;
}

} // namespace Gui
} // namespace Sonde
