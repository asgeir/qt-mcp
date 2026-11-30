/// @file qmlwindowtools.cpp
/// @brief The ui_open_qml / ui_close tools.

#include <qtmcp/eventsource.h>
#include <qtmcp/guiintegration.h>
#include <qtmcp/objecttree.h>
#include <qtmcp/qmlwindowtools.h>
#include <qtmcp/schema.h>

#include <QtCore/QJsonArray>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>

namespace QtMcp {

using namespace ObjectTree;

namespace {

/// @brief Most windows ui_open_qml keeps open at once.
constexpr int kMaxWindows = 16;
/// @brief Size of a window whose QML gives none.
constexpr QSize kDefaultSize(400, 300);
/// @brief Smallest and largest window edge the tool accepts, in logical pixels.
constexpr int kMinEdge = 50;
constexpr int kMaxEdge = 4096; ///< See kMinEdge.
/// @brief Dynamic property that marks the windows this tool created (list_windows shows it).
constexpr const char *kMarker = "qtmcpCreatedWindow";

/// @brief The `qtmcp` object of every window's context: re-emits QtMcp's events for QML.
///
/// `Connections { target: qtmcp; function onEvent(e) { ... } }` receives each
/// event as it is emitted, as the same object events_read returns (with
/// sequence 0: the server numbers events after this signal).
class QmlEventBridge : public QObject
{
    Q_OBJECT
public:
    /// @brief Creates the bridge as a child of @p parent.
    explicit QmlEventBridge(QObject *parent) : QObject(parent) { }

    // The event() signal would otherwise hide QObject::event(QEvent *)
    // (-Woverloaded-virtual); QML's onEvent handler needs the signal's name.
    using QObject::event;

    /// @brief Starts re-emitting the events of every source in @p sources not followed yet.
    void follow(const QList<EventSource *> &sources)
    {
        for (EventSource *source : sources) {
            if (m_followed.contains(source))
                continue;
            m_followed.insert(source);
            connect(source, &EventSource::eventOccurred, this,
                    [this](const QtMcp::Event &e) { Q_EMIT event(e.toJson().toVariantMap()); });
            connect(source, &QObject::destroyed, this,
                    [this, source] { m_followed.remove(source); });
        }
    }

Q_SIGNALS:
    /// @brief An event happened: {source, level, category, message, data, time, ...}.
    // NOLINTNEXTLINE(readability-inconsistent-declaration-parameter-name): moc names it _t1
    void event(const QVariantMap &event);

private:
    QSet<const QObject *> m_followed; ///< Sources already connected (compared by address only).
};

/// @brief One window opened by ui_open_qml.
struct OpenWindow
{
    QPointer<QQuickWindow> window; ///< The window (for an Item root, one we made around it).
    QPointer<QQmlContext> context; ///< Its context, holding the objects it was given.
    QStringList objects; ///< "name = object" lines, for the reply.
};

/// @brief "line:column: message" for each error.
QStringList errorLines(const QList<QQmlError> &errors)
{
    QStringList lines;
    for (const QQmlError &e : errors)
        lines << QStringLiteral("%1:%2: %3").arg(e.line()).arg(e.column()).arg(e.description());
    return lines;
}

/// @brief The windows ui_open_qml opened, their engine, and the tools' logic.
class QmlWindows : public QObject
{
public:
    /// @brief State for @p server's tools (a child of the server).
    explicit QmlWindows(Server *server)
        : QObject(server), m_server(server), m_bridge(new QmlEventBridge(this))
    {
        // Event sources added after a window opened reach `qtmcp` too: the server has no
        // signal for new sources, so look for them once a second while windows are open.
        m_followTimer.setInterval(1000);
        connect(&m_followTimer, &QTimer::timeout, this, [this] {
            if (m_windows.isEmpty()) {
                m_followTimer.stop();
            } else {
                m_bridge->follow(m_server->eventSources());
            }
        });
    }

    /// @brief Closes every window before the engine (a child) goes.
    ~QmlWindows() override
    {
        for (const OpenWindow &w : std::as_const(m_windows))
            destroy(w);
    }
    Q_DISABLE_COPY_MOVE(QmlWindows)

    /// @brief The ui_open_qml tool.
    ToolResult open(const QJsonObject &args)
    {
        QString error;
        const qsizetype replaced = replacedIndex(args, &error);
        if (!error.isEmpty())
            return ToolResult::error(error);
        if (replaced < 0 && m_windows.size() >= kMaxWindows) {
            return ToolResult::error(
                    QStringLiteral("Too many windows open (limit %1); close some with ui_close")
                            .arg(kMaxWindows));
        }
        OpenWindow w;
        w.context = new QQmlContext(engine()->rootContext(), this);
        if (!addObjects(args.value(QStringLiteral("objects")).toObject(), &w, &error)) {
            delete w.context;
            return ToolResult::error(error);
        }
        m_bridge->follow(m_server->eventSources());
        m_followTimer.start();
        w.context->setContextProperty(QStringLiteral("qtmcp"), m_bridge);

        QStringList warnings;
        const auto collect = connect(
                engine(), &QQmlEngine::warnings, this,
                [&warnings](const QList<QQmlError> &list) { warnings << errorLines(list); });
        QObject *root = create(args.value(QStringLiteral("qml")).toString(), w.context, &error);
        disconnect(collect);
        if (!root) {
            delete w.context;
            return ToolResult::error(error);
        }
        w.window = windowFor(root);
        if (replaced >= 0)
            destroy(m_windows.takeAt(replaced));
        show(w.window, args);
        m_windows << w;
        return reply(w, warnings);
    }

    /// @brief The ui_close tool.
    ToolResult close(const QJsonObject &args)
    {
        if (args.value(QStringLiteral("all")).toBool()) {
            const qsizetype n = m_windows.size();
            for (const OpenWindow &w : std::exchange(m_windows, { }))
                destroy(w);
            return ToolResult::text(QStringLiteral("Closed %1 window(s)").arg(n));
        }
        if (!args.contains(QStringLiteral("window"))) {
            return ToolResult::error(
                    QStringLiteral("Give 'window' (the id ui_open_qml returned) or 'all': true"));
        }
        QString error;
        const qsizetype i = indexOf(args.value(QStringLiteral("window")).toString(), &error);
        if (i < 0)
            return ToolResult::error(error);
        const OpenWindow w = m_windows.takeAt(i);
        const QString what = Gui::describeWindow(w.window);
        destroy(w);
        return ToolResult::text(QStringLiteral("Closed %1").arg(what));
    }

private:
    /// @brief The engine the windows run in, created on first use.
    QQmlEngine *engine()
    {
        if (!m_engine)
            m_engine = new QQmlEngine(this);
        return m_engine;
    }

    /// @brief The index of the window named by @p spec (id, title or objectName) among ours, or -1 with @p error set.
    qsizetype indexOf(const QString &spec, QString *error) const
    {
        // A window id, title or objectName, as the other tools' "window" argument.
        const QObject *o = Gui::findWindow(spec, error);
        if (!o)
            return -1;
        for (qsizetype i = 0; i < m_windows.size(); ++i) {
            if (m_windows.at(i).window == o)
                return i;
        }
        QStringList ours;
        for (const OpenWindow &w : m_windows)
            ours << Gui::describeWindow(w.window);
        *error = QStringLiteral("%1 was not opened by ui_open_qml. Windows it opened: %2")
                         .arg(describe(o),
                              ours.isEmpty() ? QStringLiteral("none")
                                             : ours.join(QStringLiteral("; ")));
        return -1;
    }

    /// @brief The index of the window the "replace" argument names, -1 if none (with @p error set if invalid).
    qsizetype replacedIndex(const QJsonObject &args, QString *error) const
    {
        if (!args.contains(QStringLiteral("replace")))
            return -1;
        return indexOf(args.value(QStringLiteral("replace")).toString(), error);
    }

    /// @brief Resolves the "objects" argument into context properties of @p w.
    static bool addObjects(const QJsonObject &objects, OpenWindow *w, QString *error)
    {
        static const QRegularExpression identifier(QStringLiteral("^[a-z_][A-Za-z0-9_]*$"));
        for (auto it = objects.begin(); it != objects.end(); ++it) {
            if (!identifier.match(it.key()).hasMatch() || it.key() == QLatin1StringView("qtmcp")) {
                *error = QStringLiteral("'%1' can't be a name in QML: use a lower-case identifier "
                                        "other than "
                                        "'qtmcp'")
                                 .arg(it.key());
                return false;
            }
            if (!it.value().isString()) {
                *error = QStringLiteral("objects.%1 must be an object spec (a string)")
                                 .arg(it.key());
                return false;
            }
            QObject *o = find(it.value().toString(), error);
            if (!o) {
                *error = QStringLiteral("objects.%1: %2").arg(it.key(), *error);
                return false;
            }
            w->context->setContextProperty(it.key(), o);
            w->objects << QStringLiteral("%1 = %2").arg(it.key(), describe(o));
        }
        return true;
    }

    /// @brief Compiles and creates @p qml in @p context. @return The root object, or nullptr with @p error set.
    QObject *create(const QString &qml, QQmlContext *context, QString *error)
    {
        QQmlComponent component(engine());
        component.setData(qml.toUtf8(),
                          QUrl(QStringLiteral("ui_open_qml-%1.qml").arg(++m_created)));
        if (component.isLoading()) {
            *error = QStringLiteral("The QML loads something asynchronously (a network import?), "
                                    "which is not supported");
            return nullptr;
        }
        QObject *root = component.isReady() ? component.create(context) : nullptr;
        if (!root) {
            *error = QStringLiteral("The QML has errors:\n")
                    + errorLines(component.errors()).join(QLatin1Char('\n'));
            return nullptr;
        }
        if (!qobject_cast<QQuickWindow *>(root) && !qobject_cast<QQuickItem *>(root)) {
            *error = QStringLiteral("The root object is a %1; it must be a Window or an Item")
                             .arg(QString::fromLatin1(root->metaObject()->className()));
            delete root;
            return nullptr;
        }
        return root;
    }

    /// @brief The window to show for @p root: root itself, or a new window holding the Item.
    static QQuickWindow *windowFor(QObject *root)
    {
        if (auto *window = qobject_cast<QQuickWindow *>(root))
            return window;
        auto *item = qobject_cast<QQuickItem *>(root);
        auto *window = new QQuickWindow;
        item->setParent(window);
        item->setParentItem(window->contentItem());
        const QSize itemSize(qRound(item->width()), qRound(item->height()));
        window->resize(itemSize.width() > 0 && itemSize.height() > 0 ? itemSize : kDefaultSize);
        const QPointer<QQuickItem> guarded(item);
        const auto fit = [window, guarded] {
            if (guarded)
                guarded->setSize(window->size());
        };
        QObject::connect(window, &QWindow::widthChanged, item, fit);
        QObject::connect(window, &QWindow::heightChanged, item, fit);
        fit();
        return window;
    }

    /// @brief Applies the title, size and flags, sets the transient parent, and shows @p w.
    void show(QQuickWindow *w, const QJsonObject &args)
    {
        // Shown here, whatever the QML said, so the flags apply from the start.
        w->setVisible(false);
        w->setProperty(kMarker, true);
        if (args.contains(QStringLiteral("title"))) {
            w->setTitle(args.value(QStringLiteral("title")).toString());
        } else if (w->title().isEmpty()) {
            w->setTitle(QStringLiteral("QtMcp window %1").arg(m_created));
        }
        QSize size = w->size().isEmpty() ? kDefaultSize : w->size();
        if (args.contains(QStringLiteral("width")))
            size.setWidth(qBound(kMinEdge, args.value(QStringLiteral("width")).toInt(), kMaxEdge));
        if (args.contains(QStringLiteral("height"))) {
            size.setHeight(
                    qBound(kMinEdge, args.value(QStringLiteral("height")).toInt(), kMaxEdge));
        }
        w->resize(size);
        // Not taking focus keeps keyboard tests on the application's own windows.
        w->setFlag(Qt::WindowDoesNotAcceptFocus,
                   !args.value(QStringLiteral("acceptFocus")).toBool());
        // With a transient parent the window is not a "primary" window, so it
        // never keeps the application running after its own windows close.
        QWindow *appWindow = applicationWindow();
        w->setTransientParent(appWindow);
        // QML can refuse a close (onClosing: close.accepted = false), and QQuickCloseEvent is
        // private API, so look on the next turn of the event loop whether the window really went.
        connect(w, &QQuickWindow::closing, this, [this, window = QPointer<QQuickWindow>(w)] {
            QTimer::singleShot(0, this, [this, window] {
                if (window && !window->isVisible())
                    forget(window);
            });
        });
        w->show();
        // Some platforms (offscreen, some window managers) activate a new window
        // regardless of the flag; give focus back to the application's window.
        if (!args.value(QStringLiteral("acceptFocus")).toBool() && appWindow
            && QGuiApplication::focusWindow() == w)
            appWindow->requestActivate();
    }

    /// @brief The application's own main or focused window (not one of ours), or nullptr.
    static QWindow *applicationWindow()
    {
        QWindow *focus = QGuiApplication::focusWindow();
        if (focus && focus->property(kMarker).toBool())
            focus = focus->transientParent();
        if (focus)
            return focus;
        const auto windows = QGuiApplication::topLevelWindows();
        for (QWindow *w : windows) {
            if (w->isVisible() && !w->transientParent() && !w->property(kMarker).toBool())
                return w;
        }
        return nullptr;
    }

    /// @brief The reply to ui_open_qml.
    static ToolResult reply(const OpenWindow &w, const QStringList &warnings)
    {
        const QString id = idFor(w.window);
        QString text =
                QStringLiteral("Opened %1 (%2x%3). Close it with ui_close {\"window\": \"%4\"}; "
                               "screenshot and object_tree work on it too.")
                        .arg(Gui::describeWindow(w.window))
                        .arg(w.window->width())
                        .arg(w.window->height())
                        .arg(id);
        if (!w.objects.isEmpty())
            text += QStringLiteral("\nObjects: ") + w.objects.join(QStringLiteral("; "));
        if (!warnings.isEmpty()) {
            text += QStringLiteral("\nWarnings while creating it:\n")
                    + warnings.join(QLatin1Char('\n'));
        }
        return ToolResult::text(text).setStructuredContent(
                { { QStringLiteral("window"), id },
                  { QStringLiteral("width"), w.window->width() },
                  { QStringLiteral("height"), w.window->height() },
                  { QStringLiteral("warnings"), QJsonArray::fromStringList(warnings) } });
    }

    /// @brief Forgets the window @p window (closed by the user) and deletes it later.
    void forget(const QQuickWindow *window)
    {
        for (qsizetype i = 0; i < m_windows.size(); ++i) {
            if (m_windows.at(i).window == window) {
                const OpenWindow closed = m_windows.takeAt(i);
                closed.window->deleteLater();
                if (closed.context)
                    closed.context->deleteLater();
                return;
            }
        }
    }

    /// @brief Destroys @p w's window (and with it the QML objects) and context.
    static void destroy(const OpenWindow &w)
    {
        delete w.window.data();
        delete w.context.data();
    }

    Server *m_server; ///< The server whose event sources the windows see.
    QmlEventBridge *m_bridge; ///< The `qtmcp` context property (a child).
    QQmlEngine *m_engine = nullptr; ///< Engine for the windows (a child), created on first use.
    QList<OpenWindow> m_windows; ///< Open windows, oldest first.
    QTimer m_followTimer; ///< Picks up event sources added later, while windows are open.
    int m_created = 0; ///< Windows created so far, for names.
};

} // namespace

void installQmlWindowTools(Server &server)
{
    if (server.hasTool(QStringLiteral("ui_open_qml")))
        return;
    auto *windows = new QmlWindows(&server);

    ToolDefinition open;
    open.name = QStringLiteral("ui_open_qml");
    open.title = QStringLiteral("Open a QML window");
    open.description = QStringLiteral("Open a window of your own inside the application, written "
                                      "in QML, e.g. to visualize live state "
                                      "next to the real UI. The root must be a Window or an Item "
                                      "(wrapped in a window). Pass application "
                                      "objects in 'objects' as {name: object spec}; the QML can "
                                      "then bind to their properties "
                                      "(`text: orders.count`), react to their signals "
                                      "(`Connections { target: orders; function onChanged() "
                                      "{} }`), or show their models. A name becomes null if its "
                                      "object is destroyed. `qtmcp` is also "
                                      "available: `Connections { target: qtmcp; function "
                                      "onEvent(e) { ... } }` receives every QtMcp event "
                                      "(Qt log, signal watches, ...) as {source, level, category, "
                                      "message, data}. The window doesn't take "
                                      "focus (unless acceptFocus) and stays above its application "
                                      "window. QML errors come back with line "
                                      "and column. Use 'replace' with a window's id or title to "
                                      "update it in place. At most %1 windows.")
                               .arg(kMaxWindows);
    open.inputSchema = Schema::object(
            {
                    { QStringLiteral("qml"),
                      Schema::property(
                              "string",
                              QStringLiteral(
                                      "QML document, e.g. \"import QtQuick\\nRectangle { width: "
                                      "200; height: 80; Text { text: x.count } }\".")) },
                    { QStringLiteral("objects"),
                      Schema::property(
                              "object",
                              QStringLiteral("Application objects to pass in: {\"name\": \"object "
                                             "spec\"}. Names are lower-case identifiers.")) },
                    { QStringLiteral("title"),
                      Schema::property(
                              "string",
                              QStringLiteral(
                                      "Window title (default: the QML's, or 'QtMcp window N').")) },
                    { QStringLiteral("width"),
                      Schema::property(
                              "integer",
                              QStringLiteral("Window width (default: the QML's, or 400).")) },
                    { QStringLiteral("height"),
                      Schema::property(
                              "integer",
                              QStringLiteral("Window height (default: the QML's, or 300).")) },
                    { QStringLiteral("replace"),
                      Schema::property(
                              "string",
                              QStringLiteral("Id or title of a window opened earlier to replace "
                                             "(kept if the new QML has errors).")) },
                    { QStringLiteral("acceptFocus"),
                      Schema::property("boolean",
                                       QStringLiteral("Let the window take keyboard focus, for "
                                                      "interactive controls (default false).")) },
            },
            { QStringLiteral("qml") });
    server.addTool(open, [windows](const QJsonObject &args) { return windows->open(args); });

    ToolDefinition close;
    close.name = QStringLiteral("ui_close");
    close.title = QStringLiteral("Close a QML window");
    close.description = QStringLiteral("Close a window opened with ui_open_qml, or all of them.");
    close.inputSchema = Schema::object({
            { QStringLiteral("window"),
              Schema::property("string",
                               QStringLiteral("Id or title of a window from ui_open_qml.")) },
            { QStringLiteral("all"),
              Schema::property("boolean",
                               QStringLiteral("Close every such window (default false).")) },
    });
    server.addTool(close, [windows](const QJsonObject &args) { return windows->close(args); });
}

} // namespace QtMcp

#include "qmlwindowtools.moc"
