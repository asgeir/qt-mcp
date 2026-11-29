/// @file windowtools.cpp
/// @brief The app_info, list_windows, screenshot and object_at tools, and installStandardTools().

#include <qtmcp/guiintegration.h>
#include <qtmcp/guitools.h>
#include <qtmcp/introspectiontools.h>
#include <qtmcp/logeventsource.h>
#include <qtmcp/objecttree.h>
#include <qtmcp/schema.h>
#include <qtmcp/stalleventsource.h>

#include <QtCore/QBuffer>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QMetaEnum>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtGui/QWindow>

namespace QtMcp {

using namespace ObjectTree;

namespace {

/// @brief Default longest edge of a screenshot, in pixels.
constexpr int kDefaultMaxScreenshotSize = 1568;

/// @brief A rectangle as {x, y, width, height}.
QJsonObject rectJson(const QRectF &r)
{
    return QJsonObject{ { QStringLiteral("x"), r.x() },
                        { QStringLiteral("y"), r.y() },
                        { QStringLiteral("width"), r.width() },
                        { QStringLiteral("height"), r.height() } };
}

/// @brief The key name of a Q_ENUM value (or its number).
template <typename E>
QString enumKey(E value)
{
    const QMetaEnum me = QMetaEnum::fromType<E>();
    const char *key = me.valueToKey(static_cast<int>(value));
    return key ? QString::fromLatin1(key) : QString::number(static_cast<int>(value));
}

/// @brief A list_windows entry.
QJsonObject windowJson(QWindow *w)
{
    const QObject *o = Gui::objectForWindow(w);
    QJsonObject j{
        { QStringLiteral("id"), idFor(w) },
        { QStringLiteral("class"), QString::fromLatin1((o ? o : w)->metaObject()->className()) },
        { QStringLiteral("title"), w->title() },
        { QStringLiteral("type"), enumKey(w->type()) },
        { QStringLiteral("geometry"), rectJson(w->geometry()) },
        { QStringLiteral("visible"), w->isVisible() },
        { QStringLiteral("exposed"), w->isExposed() },
        { QStringLiteral("active"), w->isActive() },
        { QStringLiteral("modality"), enumKey(w->modality()) },
        { QStringLiteral("devicePixelRatio"), w->devicePixelRatio() },
    };
    if (o)
        j.insert(QStringLiteral("object"), idFor(o));
    const QString name = o ? o->objectName() : w->objectName();
    if (!name.isEmpty())
        j.insert(QStringLiteral("objectName"), name);
    if (w->screen())
        j.insert(QStringLiteral("screen"), w->screen()->name());
    if (w == QGuiApplication::focusWindow())
        j.insert(QStringLiteral("focus"), true);
    if (w->property("qtmcpCreatedWindow").toBool())
        j.insert(QStringLiteral("createdBy"), QStringLiteral("ui_open_qml"));
    return j;
}

// --- app_info ------------------------------------------------------------

/// @brief The app_info tool.
ToolResult appInfo(const QJsonObject & /*args*/)
{
    QJsonArray screens;
    for (const QScreen *s : QGuiApplication::screens()) {
        screens.append(
                QJsonObject{ { QStringLiteral("name"), s->name() },
                             { QStringLiteral("geometry"), rectJson(s->geometry()) },
                             { QStringLiteral("devicePixelRatio"), s->devicePixelRatio() } });
    }
    QJsonObject info{
        { QStringLiteral("applicationName"), QCoreApplication::applicationName() },
        { QStringLiteral("applicationVersion"), QCoreApplication::applicationVersion() },
        { QStringLiteral("organizationName"), QCoreApplication::organizationName() },
        { QStringLiteral("pid"), QCoreApplication::applicationPid() },
        { QStringLiteral("qtVersion"), QString::fromLatin1(qVersion()) },
        { QStringLiteral("platform"), QGuiApplication::platformName() },
        { QStringLiteral("applicationState"), enumKey(QGuiApplication::applicationState()) },
        { QStringLiteral("arguments"), QJsonArray::fromStringList(QCoreApplication::arguments()) },
        { QStringLiteral("screens"), screens },
    };
    if (QWindow *w = QGuiApplication::focusWindow())
        info.insert(QStringLiteral("focusWindow"), Gui::describeWindow(w));
    if (const QObject *f = QGuiApplication::focusObject())
        info.insert(QStringLiteral("focusObject"), describe(f));
    return ToolResult::structured(info);
}

/// @brief Registers app_info.
void installAppInfo(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("app_info");
    def.title = QStringLiteral("Application info");
    def.description = QStringLiteral("Application name/version, process id, Qt version, platform, "
                                     "screens, focus window and focused object.");
    def.inputSchema = Schema::object({ });
    def.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    server.addTool(def, appInfo);
}

// --- list_windows --------------------------------------------------------

/// @brief The list_windows tool.
ToolResult listWindows(const QJsonObject &args)
{
    const bool all = args.value(QStringLiteral("includeHidden")).toBool(false);
    QJsonArray list;
    for (QWindow *w : QGuiApplication::topLevelWindows()) {
        if (all || w->isVisible())
            list.append(windowJson(w));
    }
    return ToolResult::structured(QJsonObject{ { QStringLiteral("windows"), list } });
}

/// @brief Registers list_windows.
void installListWindows(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("list_windows");
    def.title = QStringLiteral("List windows");
    def.description = QStringLiteral(
            "List top-level windows with id, class, title, type, global geometry, visibility and "
            "focus. "
            "Window ids (or titles) can be passed as 'window' to the screenshot and input tools.");
    def.inputSchema = Schema::object({
            { QStringLiteral("includeHidden"),
              Schema::property("boolean",
                               QStringLiteral("Include hidden windows (default false).")) },
    });
    def.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    server.addTool(def, listWindows);
}

// --- screenshot ----------------------------------------------------------

/// @brief What a screenshot shows: a window, and the part of it to keep.
struct Capture
{
    QWindow *window = nullptr; ///< Window to grab.
    QRectF crop; ///< Region to keep, in window coordinates.
    QString what; ///< Description of the window or object, for the reply.
};

/// @brief Resolves the "object" or "window" argument of screenshot.
/// @return The capture, or std::nullopt with @p error set.
std::optional<Capture> captureFor(const QJsonObject &args, QString *error)
{
    Capture c;
    if (args.contains(QStringLiteral("object"))) {
        QObject *o = find(args.value(QStringLiteral("object")).toString(), error);
        if (!o)
            return std::nullopt;
        if (!Gui::objectGeometry(o, &c.window, &c.crop) || !c.window) {
            *error = QStringLiteral("%1 is not shown in a window").arg(describe(o));
            return std::nullopt;
        }
        c.what = describe(o);
    } else {
        c.window = Gui::findWindow(args.value(QStringLiteral("window")).toString(), error);
        if (!c.window)
            return std::nullopt;
        c.crop = QRectF(QPointF(0, 0), QSizeF(c.window->size()));
        c.what = Gui::describeWindow(c.window);
    }
    if (!c.window->isVisible()) {
        *error = QStringLiteral("%1 is not visible").arg(Gui::describeWindow(c.window));
        return std::nullopt;
    }
    return c;
}

/// @brief Grabs @p c and scales it to logical size, or smaller to fit @p maxSize.
/// @param c What to capture.
/// @param maxSize Longest edge of the result.
/// @param scale Receives image pixels per logical pixel.
/// @param error Receives why it failed.
/// @return The image, or a null image.
QImage grabScaled(const Capture &c, int maxSize, double *scale, QString *error)
{
    QImage image = Gui::grabWindow(c.window, error);
    if (image.isNull())
        return { };

    const double dpr =
            c.window->width() > 0 ? static_cast<double>(image.width()) / c.window->width() : 1.0;
    const QRect pixelRect =
            QRectF(c.crop.x() * dpr, c.crop.y() * dpr, c.crop.width() * dpr, c.crop.height() * dpr)
                    .toAlignedRect()
            & image.rect();
    if (pixelRect.isEmpty()) {
        *error = QStringLiteral("%1 has an empty visible area").arg(c.what);
        return { };
    }
    image = image.copy(pixelRect);
    image.setDevicePixelRatio(1);

    // Logical resolution, so image pixels are window coordinates, unless that exceeds maxSize.
    const double longest = qMax(c.crop.width(), c.crop.height());
    *scale = longest > maxSize ? maxSize / longest : 1.0;
    const QSize outSize(qMax(1, qRound(c.crop.width() * *scale)),
                        qMax(1, qRound(c.crop.height() * *scale)));
    if (outSize != image.size())
        image = image.scaled(outSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return image;
}

/// @brief Encodes @p image as PNG, or as JPEG with @p quality if @p jpeg. Empty on failure.
QByteArray encodeImage(QImage image, bool jpeg, int quality)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (jpeg) {
        image.convertTo(QImage::Format_RGB32);
        image.save(&buffer, "JPEG", quality);
    } else {
        image.save(&buffer, "PNG");
    }
    return bytes;
}

/// @brief The screenshot tool.
ToolResult screenshot(const QJsonObject &args)
{
    QString error;
    const auto capture = captureFor(args, &error);
    if (!capture)
        return ToolResult::error(error);

    const int maxSize = qBound(
            64, args.value(QStringLiteral("maxSize")).toInt(kDefaultMaxScreenshotSize), 8192);
    double scale = 1.0;
    const QImage image = grabScaled(*capture, maxSize, &scale, &error);
    if (image.isNull())
        return ToolResult::error(error);

    const bool jpeg = args.value(QStringLiteral("format")).toString() == QLatin1StringView("jpeg");
    const QByteArray bytes = encodeImage(
            image, jpeg, qBound(1, args.value(QStringLiteral("quality")).toInt(85), 100));
    if (bytes.isEmpty())
        return ToolResult::error(QStringLiteral("Encoding the image failed"));

    const QRectF &crop = capture->crop;
    const QString mapping = qFuzzyCompare(scale, 1.0) && crop.topLeft().isNull()
            ? QStringLiteral("Image pixels are window coordinates.")
            : QStringLiteral(
                      "Window coordinate = (%1 + px / %2, %3 + py / %2) for image pixel (px, py).")
                      .arg(crop.x())
                      .arg(scale)
                      .arg(crop.y());
    return ToolResult()
            .addImage(bytes, jpeg ? QStringLiteral("image/jpeg") : QStringLiteral("image/png"))
            .addText(QStringLiteral("%1, %2x%3 px. %4")
                             .arg(capture->what)
                             .arg(image.width())
                             .arg(image.height())
                             .arg(mapping));
}

/// @brief Registers screenshot.
void installScreenshot(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("screenshot");
    def.title = QStringLiteral("Screenshot");
    def.description = QStringLiteral(
            "Capture a window (default: the focused or main window) or a single object "
            "(widget / Qt Quick item) as an image. Rendered by the application itself, so it works "
            "for occluded windows.");
    def.inputSchema = Schema::object({
            { QStringLiteral("window"),
              Schema::property("string",
                               QStringLiteral("Window id, title or objectName (optional).")) },
            { QStringLiteral("object"),
              Schema::property("string",
                               QStringLiteral("Object spec; crops to that object (optional).")) },
            { QStringLiteral("maxSize"),
              Schema::property("integer",
                               QStringLiteral("Longest edge in pixels; larger captures are scaled "
                                              "down (default 1568).")) },
            { QStringLiteral("format"),
              Schema::enumProperty({ QStringLiteral("png"), QStringLiteral("jpeg") },
                                   QStringLiteral("Image format (default png).")) },
            { QStringLiteral("quality"),
              Schema::property("integer", QStringLiteral("JPEG quality 1-100 (default 85).")) },
    });
    def.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    server.addTool(def, screenshot);
}

// --- object_at -----------------------------------------------------------

/// @brief The object_at tool.
ToolResult objectAt(const QJsonObject &args)
{
    QString error;
    QWindow *window = Gui::findWindow(args.value(QStringLiteral("window")).toString(), &error);
    if (!window)
        return ToolResult::error(error);
    const QPointF pos(args.value(QStringLiteral("x")).toDouble(),
                      args.value(QStringLiteral("y")).toDouble());
    QObject *o = Gui::objectAt(window, pos);
    if (!o) {
        return ToolResult::text(QStringLiteral("Nothing found at (%1, %2) in %3")
                                        .arg(pos.x())
                                        .arg(pos.y())
                                        .arg(Gui::describeWindow(window)));
    }
    QStringList lines{ describe(o) };
    for (const QObject *p = o->parent(); p && lines.size() < 30; p = p->parent())
        lines << QStringLiteral("  in ") + describe(p);
    QWindow *w = nullptr;
    QRectF r;
    if (Gui::objectGeometry(o, &w, &r)) {
        lines.insert(1,
                     QStringLiteral("  geometry in window: %1,%2 %3x%4")
                             .arg(r.x())
                             .arg(r.y())
                             .arg(r.width())
                             .arg(r.height()));
    }
    return ToolResult::text(lines.join(QLatin1Char('\n')));
}

/// @brief Registers object_at.
void installObjectAt(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("object_at");
    def.title = QStringLiteral("Object at point");
    def.description =
            QStringLiteral("Hit-test: the deepest widget / Qt Quick item at a window coordinate, "
                           "with its ancestors.");
    def.inputSchema = Schema::object(
            {
                    { QStringLiteral("window"),
                      Schema::property(
                              "string",
                              QStringLiteral("Window id, title or objectName (optional).")) },
                    { QStringLiteral("x"),
                      Schema::property("number", QStringLiteral("X in window coordinates.")) },
                    { QStringLiteral("y"),
                      Schema::property("number", QStringLiteral("Y in window coordinates.")) },
            },
            { QStringLiteral("x"), QStringLiteral("y") });
    def.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    server.addTool(def, objectAt);
}

// --- object_layout ---------------------------------------------------------

/// @brief The object_layout tool: the integration's layout facts, notes first.
ToolResult objectLayout(const QJsonObject &args)
{
    QString error;
    QObject *o = find(args.value(QStringLiteral("object")).toString(), &error);
    if (!o)
        return ToolResult::error(error);
    const auto info = Gui::layoutInfo(o);
    if (!info) {
        return ToolResult::error(
                QStringLiteral("%1 is not a widget or Qt Quick item").arg(describe(o)));
    }
    QStringList lines{ describe(o) };
    const QJsonArray notes = info->value(QStringLiteral("notes")).toArray();
    for (const auto &n : notes)
        lines << QStringLiteral("! ") + n.toString();
    for (auto it = info->begin(); it != info->end(); ++it) {
        if (it.key() == QLatin1StringView("notes"))
            continue;
        if (it.value().isArray() && it.value().toArray().isEmpty())
            continue;
        const QString value = it.value().isString()
                ? it.value().toString()
                : QString::fromUtf8(
                          QJsonDocument(QJsonArray{ it.value() }).toJson(QJsonDocument::Compact))
                          .mid(1)
                          .chopped(1);
        lines << QStringLiteral("%1: %2").arg(it.key(), value);
    }
    return ToolResult::text(lines.join(QLatin1Char('\n'))).setStructuredContent(*info);
}

/// @brief Registers object_layout.
void installObjectLayout(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("object_layout");
    def.title = QStringLiteral("Layout of an object");
    def.description = QStringLiteral("Explain the size and placement of a widget or Qt Quick item: "
                                     "why it is too small, cut off, hidden or "
                                     "overlapped. Lines starting with '!' are findings (smaller "
                                     "than its size hint, held at its maximum size, "
                                     "clipped, overlapped by siblings stacked above it, ...). "
                                     "Widgets: geometry, sizeHint, minimumSizeHint, "
                                     "minimum/maximum size, sizePolicy, the layout it is in and "
                                     "its own layout, visibleRegion, siblingsAbove. "
                                     "Qt Quick items: geometry, scene geometry, implicit size, "
                                     "anchors, z, opacity, clipping by an ancestor, "
                                     "itemsAbove.");
    def.inputSchema = Schema::object(
            {
                    { QStringLiteral("object"),
                      Schema::property("string",
                                       QStringLiteral("Object spec of a widget or item.")) },
            },
            { QStringLiteral("object") });
    def.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    server.addTool(def, objectLayout);
}

/// @brief Whether @p server already has a LogEventSource.
bool hasLogSource(const Server &server)
{
    const auto sources = server.eventSources();
    return std::any_of(sources.cbegin(), sources.cend(), [](const EventSource *s) {
        return qobject_cast<const LogEventSource *>(s) != nullptr;
    });
}

} // namespace

void installWindowTools(Server &server)
{
    server.appendInstructions(QStringLiteral(
            "Use list_windows to see the application's windows and screenshot to look at them. "
            "Screenshot pixels map to window coordinates as stated in the screenshot's text; "
            "mouse tools take window coordinates (logical pixels, origin at the window's top-left "
            "content corner) or an object spec, which targets the object's center."));
    installAppInfo(server);
    installListWindows(server);
    installScreenshot(server);
    installObjectAt(server);
    installObjectLayout(server);
}

void installStandardTools(Server &server)
{
    // Native file and colour dialogs are outside Qt, where no tool can reach them.
    if (qEnvironmentVariableIntValue("QTMCP_NON_NATIVE_DIALOGS") != 0) {
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        qInfo("QtMcp: QTMCP_NON_NATIVE_DIALOGS is set; using Qt's own dialogs instead of the "
              "platform's");
    }
    const auto sources = server.eventSources();
    if (std::none_of(sources.cbegin(), sources.cend(), [](const EventSource *s) {
            return qobject_cast<const StallEventSource *>(s) != nullptr;
        })) {
        auto *stalls = new StallEventSource(250, &server);
        stalls->setBackgroundCheck(
                [] { return QGuiApplication::applicationState() != Qt::ApplicationActive; });
        server.addEventSource(stalls);
    }
    if (!hasLogSource(server)) {
        auto *log = new LogEventSource(&server);
        if (log->isActive()) {
            server.addEventSource(log);
        } else {
            delete log;
        }
    }
    installIntrospectionTools(server);
    installWindowTools(server);
    installInputTools(server);
    installActionTools(server);
    installModelTools(server);
}

} // namespace QtMcp
