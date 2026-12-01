/// @file windowtools.cpp
/// @brief The app_info, window_list, window_resize, screenshot, object_at and layout_explain
///        tools, and installStandardTools().

#include "environment_p.h"
#include "instance_p.h"
#include "overflowtools_p.h"

#include <sonde/guiintegration.h>
#include <sonde/guitools.h>
#include <sonde/instance.h>
#include <sonde/introspectiontools.h>
#include <sonde/logeventsource.h>
#include <sonde/objecttree.h>
#include <sonde/schema.h>
#include <sonde/stalleventsource.h>

#include <QtCore/QBuffer>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QMetaEnum>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtGui/QWindow>

#include <utility>

namespace Sonde {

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

/// @brief @p value as QMetaEnum takes it: quint64 since Qt 6.9, int before.
///
/// Converting a negative value to quint64 sign-extends it, which Qt 6.9 expects.
auto metaEnumValue(int value)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    return static_cast<quint64>(value);
#else
    return value;
#endif
}

/// @brief The key name of a Q_ENUM value (or its number).
template <typename E>
QString enumKey(E value)
{
    const QMetaEnum me = QMetaEnum::fromType<E>();
    const char *key = me.valueToKey(metaEnumValue(static_cast<int>(value)));
    return key ? QString::fromLatin1(key) : QString::number(static_cast<int>(value));
}

/// @brief A window_list entry.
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
    if (w->property("sondeCreatedWindow").toBool())
        j.insert(QStringLiteral("createdBy"), QStringLiteral("ui_open"));
    return j;
}

// --- app_info ------------------------------------------------------------

/// @brief The endpoints @p server listens on, so a client can tell which copy it reached.
QJsonObject endpointsJson(const Server &server)
{
    QJsonObject endpoints;
    if (server.isListeningLocal())
        endpoints.insert(QStringLiteral("local"), server.localServerName());
    if (server.isListeningHttp())
        endpoints.insert(QStringLiteral("http"), server.httpUrl().toString());
    return endpoints;
}

/// @brief The app_info tool.
ToolResult appInfo(const Server &server)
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
        // Which build this is, for telling the copies of several checkouts apart (design 0018).
        { QStringLiteral("executable"), Instance::executablePath() },
        { QStringLiteral("workingDirectory"), QDir::currentPath() },
        { QStringLiteral("instance"), instanceKey() },
        { QStringLiteral("endpoints"), endpointsJson(server) },
        { QStringLiteral("screens"), screens },
    };
    if (QWindow *w = QGuiApplication::focusWindow())
        info.insert(QStringLiteral("focusWindow"), Gui::describeWindow(w));
    if (const QObject *f = QGuiApplication::focusObject())
        info.insert(QStringLiteral("focusObject"), describe(f));
    const QJsonObject extra = Gui::appInfo();
    for (auto it = extra.begin(); it != extra.end(); ++it)
        info.insert(it.key(), it.value());
    // Old QTMCP_ environment variables still in use (design 0026), so an agent sees them.
    if (const QStringList old = Environment::oldNamesInUse(); !old.isEmpty())
        info.insert(QStringLiteral("notes"), QJsonArray::fromStringList(old));
    return ToolResult::structured(info);
}

/// @brief Registers app_info.
void installAppInfo(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("app_info");
    def.title = QStringLiteral("Application info");
    def.description = QStringLiteral(
            "Application name/version, process id, Qt version, platform, screens, focus window "
            "and focused object. Also which build this is: the executable's path, the working "
            "directory, the instance key and the endpoints it listens on. With several "
            "checkouts, check that the executable is in yours.");
    def.inputSchema = Schema::object({ });
    def.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    server.addTool(def, [&server](const QJsonObject & /*args*/) { return appInfo(server); });
}

// --- window_list --------------------------------------------------------

/// @brief The window_list tool.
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

/// @brief Registers window_list.
void installListWindows(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("window_list");
    def.title = QStringLiteral("List windows");
    def.description = QStringLiteral(
            "List top-level windows with id, class, title, type, global geometry, visibility and "
            "focus. "
            "Window ids (or titles) can be passed as 'window' to window_screenshot and the input "
            "tools.");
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

/// @brief A line per open popup of @p window that has its own window, so a
///        screenshot of @p window doesn't show it (a combo box's list, a menu).
QString popupWindowsNote(QWindow *window)
{
    QString note;
    const QList<OpenPopup> popups = Gui::openPopups(window);
    for (const OpenPopup &p : popups) {
        if (!p.window || p.window == window)
            continue;
        note += QStringLiteral("\nNot in this image: an open popup of %1, in its own window; "
                               "capture it with window \"%2\".")
                        .arg(describeBrief(p.opener), ObjectTree::idFor(p.window));
    }
    return note;
}

/// @brief The window_screenshot tool.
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
                             .arg(mapping)
                     + popupWindowsNote(capture->window));
}

/// @brief Registers screenshot.
void installScreenshot(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("window_screenshot");
    def.title = QStringLiteral("Screenshot");
    def.description = QStringLiteral(
            "Capture a window (default: the focused or main window) or a single object "
            "(widget / Qt Quick item) as an image. Rendered by the application itself, so it works "
            "for occluded windows. Popups in their own window (a widget combo box's list, menus) "
            "are not in the image; the reply names their windows.");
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

// --- window_resize ---------------------------------------------------------

/// @brief How often window_resize checks whether the new size has arrived, in milliseconds.
constexpr int kResizePollMs = 20;
/// @brief How long window_resize waits for the new size, in milliseconds.
constexpr int kResizeWaitMs = 2000;
/// @brief A size that hasn't changed for this long is final, even if it isn't the one asked
///        for (a minimum size, say), in milliseconds.
constexpr int kResizeStableMs = 100;
/// @brief Default time to let layouts settle after a resize, in milliseconds.
constexpr int kDefaultResizeSettleMs = 100;

/// @brief "WxH".
QString sizeText(const QSize &s)
{
    return QStringLiteral("%1x%2").arg(s.width()).arg(s.height());
}

/// @brief Why @p window may not have the size @p asked, as notes.
QStringList resizeNotes(const QWindow *window, const QObject *object, const QSize &asked)
{
    QStringList notes;
    if (window->windowStates() & (Qt::WindowMaximized | Qt::WindowFullScreen))
        notes << QStringLiteral("the window is maximized or full screen");
    // A widget's limits are its own properties; a QWindow's are on the window.
    const QSize minimum = object && object->property("minimumSize").isValid()
            ? object->property("minimumSize").toSize()
            : window->minimumSize();
    const QSize maximum = object && object->property("maximumSize").isValid()
            ? object->property("maximumSize").toSize()
            : window->maximumSize();
    if (asked.width() < minimum.width() || asked.height() < minimum.height())
        notes << QStringLiteral("smaller than its minimum size %1").arg(sizeText(minimum));
    if (asked.width() > maximum.width() || asked.height() > maximum.height())
        notes << QStringLiteral("larger than its maximum size %1").arg(sizeText(maximum));
    if (const QScreen *screen = window->screen()) {
        const QSize available = screen->availableSize();
        if (asked.width() > available.width() || asked.height() > available.height()) {
            notes << QStringLiteral("larger than the screen's available area %1")
                             .arg(sizeText(available));
        }
    }
    return notes;
}

/// @brief The reply to window_resize: the size before and after, and why it differs from @p asked.
QString resizeReply(QWindow *window, const QObject *object, const QSize &before, const QSize &asked)
{
    const QSize now = window->size();
    QString text = QStringLiteral("%1: %2 -> %3")
                           .arg(Gui::describeWindow(window), sizeText(before), sizeText(now));
    if (now == asked)
        return text;
    text += QStringLiteral("\nNote: asked for %1").arg(sizeText(asked));
    const QStringList notes = resizeNotes(window, object, asked);
    if (notes.isEmpty())
        return text + QStringLiteral(" (the window system may not allow it)");
    return text + QStringLiteral(": ") + notes.join(QStringLiteral("; "));
}

/// @brief One window_resize call waiting for its window to take the new size.
///
/// Polls until the window has the size asked for, or a size that has stayed
/// the same for kResizeStableMs (limits can give another one), or until
/// kResizeWaitMs; then waits settleMs for layouts and replies. Deletes itself.
class ResizeWait : public QObject
{
public:
    /// @brief Starts waiting; parented to the call's context.
    ResizeWait(ToolCall call, QWindow *window, QObject *object, QSize before, QSize asked,
               int settleMs)
        : QObject(call.context()),
          m_call(std::move(call)),
          m_window(window),
          m_object(object),
          m_before(before),
          m_asked(asked),
          m_last(before),
          m_settleMs(settleMs)
    {
        connect(&m_timer, &QTimer::timeout, this, &ResizeWait::poll);
        m_timer.start(kResizePollMs);
    }

private:
    /// @brief Checks the size; once it is final, waits for layouts and replies.
    void poll()
    {
        if (!m_window) {
            m_call.fail(QStringLiteral("The window closed while it was being resized."));
            deleteLater();
            return;
        }
        m_waited += kResizePollMs;
        const QSize now = m_window->size();
        m_stable = now == m_last ? m_stable + kResizePollMs : 0;
        m_last = now;
        const bool settledElsewhere = now != m_before && m_stable >= kResizeStableMs;
        if (now != m_asked && !settledElsewhere && m_waited < kResizeWaitMs)
            return;
        m_timer.stop();
        // Layouts and Qt Quick's polish run on later passes of the event loop.
        QTimer::singleShot(m_settleMs, this, [this] {
            if (m_window) {
                m_call.finish(ToolResult::text(resizeReply(m_window, m_object, m_before, m_asked)));
            } else {
                m_call.fail(QStringLiteral("The window closed while it was being resized."));
            }
            deleteLater();
        });
    }

    ToolCall m_call; ///< The call to answer.
    QPointer<QWindow> m_window; ///< The window being resized.
    QPointer<QObject> m_object; ///< Its widget or other object, if any.
    QSize m_before; ///< Its size before.
    QSize m_asked; ///< The size asked for.
    QSize m_last; ///< The size at the last poll.
    int m_settleMs; ///< Time to let layouts settle once the size is final.
    int m_waited = 0; ///< Time waited so far.
    int m_stable = 0; ///< How long the size has stayed m_last.
    QTimer m_timer; ///< The poll timer.
};

/// @brief The window_resize tool: resize, wait for the size to arrive, then let layouts settle.
void windowResize(const ToolCall &call)
{
    const QJsonObject args = call.arguments();
    QString error;
    QWindow *window = Gui::findWindow(args.value(QStringLiteral("window")).toString(), &error);
    if (!window) {
        call.fail(error);
        return;
    }
    if (!args.contains(QStringLiteral("width")) && !args.contains(QStringLiteral("height"))) {
        call.fail(QStringLiteral("Give width, height or both."));
        return;
    }
    const QSize before = window->size();
    const QSize asked(args.value(QStringLiteral("width")).toInt(before.width()),
                      args.value(QStringLiteral("height")).toInt(before.height()));
    if (asked.width() <= 0 || asked.height() <= 0) {
        call.fail(QStringLiteral("width and height must be positive."));
        return;
    }
    // A widget's window must be resized through the widget, or the widget
    // keeps its old geometry; QWidget has a writable size property, QWindow doesn't.
    QObject *object = Gui::objectForWindow(window);
    if (!object || !object->setProperty("size", asked))
        window->resize(asked);
    const int settle =
            qBound(0, args.value(QStringLiteral("settleMs")).toInt(kDefaultResizeSettleMs), 10000);
    new ResizeWait(call, window, object, before, asked, settle);
}

/// @brief Registers window_resize.
void installWindowResize(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("window_resize");
    def.title = QStringLiteral("Resize window");
    def.description = QStringLiteral(
            "Resize a top-level window, wait until it has the new size and its layouts have "
            "settled, and reply with the size before and after. Use it to check how the UI "
            "behaves at other sizes: then layout_explain, screenshot, or a state_snapshot taken "
            "before and state_diff after to see what moved.");
    def.inputSchema = Schema::object({
            { QStringLiteral("window"),
              Schema::property("string",
                               QStringLiteral("Window id, title or objectName (default: "
                                              "focused/main window).")) },
            { QStringLiteral("width"),
              Schema::property("integer",
                               QStringLiteral("New width in logical pixels (default: as now).")) },
            { QStringLiteral("height"),
              Schema::property("integer",
                               QStringLiteral("New height in logical pixels (default: as now).")) },
            { QStringLiteral("settleMs"),
              Schema::property("integer",
                               QStringLiteral("Milliseconds to let layouts settle after the "
                                              "resize (default %1).")
                                       .arg(kDefaultResizeSettleMs)) },
    });
    server.addAsyncTool(def, windowResize);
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

// --- layout_explain ---------------------------------------------------------

/// @brief The layout_explain tool: the integration's layout facts, notes first.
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

/// @brief Registers layout_explain.
void installObjectLayout(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("layout_explain");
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
            "Use window_list to see the application's windows and screenshot to look at them. "
            "Screenshot pixels map to window coordinates as stated in the screenshot's text; "
            "mouse tools take window coordinates (logical pixels, origin at the window's top-left "
            "content corner) or an object spec, which targets the object's center."));
    installAppInfo(server);
    installListWindows(server);
    installWindowResize(server);
    installScreenshot(server);
    installObjectAt(server);
    installObjectLayout(server);
    installLayoutOverflow(server);
}

void installStandardTools(Server &server)
{
    // Native file and colour dialogs are outside Qt, where no tool can reach them.
    if (Environment::intValue("SONDE_NON_NATIVE_DIALOGS") != 0) {
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        qInfo("Sonde: SONDE_NON_NATIVE_DIALOGS is set; using Qt's own dialogs instead of the "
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

} // namespace Sonde
