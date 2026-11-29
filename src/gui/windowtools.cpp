/// @file windowtools.cpp
/// @brief The app_info, list_windows, screenshot and object_at tools, and installStandardTools().

#include <qtmcp/guiintegration.h>
#include <qtmcp/guitools.h>
#include <qtmcp/introspectiontools.h>
#include <qtmcp/logeventsource.h>
#include <qtmcp/objecttree.h>

#include <QtCore/QBuffer>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QMetaEnum>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtGui/QWindow>

namespace QtMcp {

using namespace ObjectTree;

/// @brief A JSON Schema property of @p type.
static QJsonObject prop(const char *type, const QString &description)
{
    return QJsonObject{{QStringLiteral("type"), QString::fromLatin1(type)},
                       {QStringLiteral("description"), description}};
}

/// @brief A rectangle as {x, y, width, height}.
static QJsonObject rectJson(const QRectF &r)
{
    return QJsonObject{{QStringLiteral("x"), r.x()}, {QStringLiteral("y"), r.y()},
                       {QStringLiteral("width"), r.width()}, {QStringLiteral("height"), r.height()}};
}

/// @brief The key name of a Q_ENUM value (or its number).
template <typename E>
static QString enumKey(E value)
{
    const QMetaEnum me = QMetaEnum::fromType<E>();
    const char *key = me.valueToKey(int(value));
    return key ? QString::fromLatin1(key) : QString::number(int(value));
}

/// @brief A list_windows entry.
static QJsonObject windowJson(QWindow *w)
{
    const QObject *o = Gui::objectForWindow(w);
    QJsonObject j{
        {QStringLiteral("id"), idFor(w)},
        {QStringLiteral("class"), QString::fromLatin1((o ? o : w)->metaObject()->className())},
        {QStringLiteral("title"), w->title()},
        {QStringLiteral("type"), enumKey(w->type())},
        {QStringLiteral("geometry"), rectJson(w->geometry())},
        {QStringLiteral("visible"), w->isVisible()},
        {QStringLiteral("exposed"), w->isExposed()},
        {QStringLiteral("active"), w->isActive()},
        {QStringLiteral("modality"), enumKey(w->modality())},
        {QStringLiteral("devicePixelRatio"), w->devicePixelRatio()},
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
    return j;
}

void installWindowTools(Server &server)
{
    server.appendInstructions(QStringLiteral(
        "Use list_windows to see the application's windows and screenshot to look at them. "
        "Screenshot pixels map to window coordinates as stated in the screenshot's text; "
        "mouse tools take window coordinates (logical pixels, origin at the window's top-left "
        "content corner) or an object spec, which targets the object's center."));

    // --- app_info -----------------------------------------------------------
    {
        ToolDefinition def;
        def.name = QStringLiteral("app_info");
        def.title = QStringLiteral("Application info");
        def.description = QStringLiteral("Application name/version, process id, Qt version, platform, "
                                         "screens, focus window and focused object.");
        def.inputSchema = QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                      {QStringLiteral("properties"), QJsonObject{}}};
        def.annotations = QJsonObject{{QStringLiteral("readOnlyHint"), true}};
        server.addTool(def, [](const QJsonObject &) {
            QJsonArray screens;
            for (const QScreen *s : QGuiApplication::screens()) {
                screens.append(QJsonObject{{QStringLiteral("name"), s->name()},
                                           {QStringLiteral("geometry"), rectJson(s->geometry())},
                                           {QStringLiteral("devicePixelRatio"), s->devicePixelRatio()}});
            }
            QJsonObject info{
                {QStringLiteral("applicationName"), QCoreApplication::applicationName()},
                {QStringLiteral("applicationVersion"), QCoreApplication::applicationVersion()},
                {QStringLiteral("organizationName"), QCoreApplication::organizationName()},
                {QStringLiteral("pid"), QCoreApplication::applicationPid()},
                {QStringLiteral("qtVersion"), QString::fromLatin1(qVersion())},
                {QStringLiteral("platform"), QGuiApplication::platformName()},
                {QStringLiteral("applicationState"), enumKey(QGuiApplication::applicationState())},
                {QStringLiteral("arguments"), QJsonArray::fromStringList(QCoreApplication::arguments())},
                {QStringLiteral("screens"), screens},
            };
            if (QWindow *w = QGuiApplication::focusWindow())
                info.insert(QStringLiteral("focusWindow"), Gui::describeWindow(w));
            if (const QObject *f = QGuiApplication::focusObject())
                info.insert(QStringLiteral("focusObject"), describe(f));
            return ToolResult::structured(info);
        });
    }

    // --- list_windows -------------------------------------------------------
    {
        ToolDefinition def;
        def.name = QStringLiteral("list_windows");
        def.title = QStringLiteral("List windows");
        def.description = QStringLiteral(
            "List top-level windows with id, class, title, type, global geometry, visibility and focus. "
            "Window ids (or titles) can be passed as 'window' to the screenshot and input tools.");
        def.inputSchema = QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"), QJsonObject{
                {QStringLiteral("includeHidden"), prop("boolean", QStringLiteral("Include hidden windows (default false)."))}}}};
        def.annotations = QJsonObject{{QStringLiteral("readOnlyHint"), true}};
        server.addTool(def, [](const QJsonObject &args) {
            const bool all = args.value(QStringLiteral("includeHidden")).toBool(false);
            QJsonArray list;
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                if (all || w->isVisible())
                    list.append(windowJson(w));
            }
            return ToolResult::structured(QJsonObject{{QStringLiteral("windows"), list}});
        });
    }

    // --- screenshot ---------------------------------------------------------
    {
        ToolDefinition def;
        def.name = QStringLiteral("screenshot");
        def.title = QStringLiteral("Screenshot");
        def.description = QStringLiteral(
            "Capture a window (default: the focused or main window) or a single object "
            "(widget / Qt Quick item) as an image. Rendered by the application itself, so it works "
            "for occluded windows.");
        def.inputSchema = QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"), QJsonObject{
                {QStringLiteral("window"), prop("string", QStringLiteral("Window id, title or objectName (optional)."))},
                {QStringLiteral("object"), prop("string", QStringLiteral("Object spec; crops to that object (optional)."))},
                {QStringLiteral("maxSize"), prop("integer", QStringLiteral("Longest edge in pixels; larger captures are scaled down (default 1568)."))},
                {QStringLiteral("format"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                                       {QStringLiteral("enum"), QJsonArray{QStringLiteral("png"), QStringLiteral("jpeg")}},
                                                       {QStringLiteral("description"), QStringLiteral("Image format (default png).")}}},
                {QStringLiteral("quality"), prop("integer", QStringLiteral("JPEG quality 1-100 (default 85)."))},
            }}};
        def.annotations = QJsonObject{{QStringLiteral("readOnlyHint"), true}};

        server.addTool(def, [](const QJsonObject &args) {
            QString error;
            QWindow *window = nullptr;
            QRectF crop;
            QString what;
            if (args.contains(QStringLiteral("object"))) {
                QObject *o = find(args.value(QStringLiteral("object")).toString(), &error);
                if (!o)
                    return ToolResult::error(error);
                if (!Gui::objectGeometry(o, &window, &crop) || !window)
                    return ToolResult::error(QStringLiteral("%1 is not shown in a window").arg(describe(o)));
                what = describe(o);
            } else {
                window = Gui::findWindow(args.value(QStringLiteral("window")).toString(), &error);
                if (!window)
                    return ToolResult::error(error);
                crop = QRectF(QPointF(0, 0), QSizeF(window->size()));
                what = Gui::describeWindow(window);
            }
            if (!window->isVisible())
                return ToolResult::error(QStringLiteral("%1 is not visible").arg(Gui::describeWindow(window)));

            QImage image = Gui::grabWindow(window, &error);
            if (image.isNull())
                return ToolResult::error(error);

            const double dpr = window->width() > 0 ? static_cast<double>(image.width()) / window->width() : 1.0;
            const QRect pixelRect = QRectF(crop.x() * dpr, crop.y() * dpr, crop.width() * dpr, crop.height() * dpr)
                                        .toAlignedRect() & image.rect();
            if (pixelRect.isEmpty())
                return ToolResult::error(QStringLiteral("%1 has an empty visible area").arg(what));
            image = image.copy(pixelRect);
            image.setDevicePixelRatio(1);

            // Deliver at logical resolution so image pixels == window coordinates,
            // unless that exceeds maxSize.
            const int maxSize = qBound(64, args.value(QStringLiteral("maxSize")).toInt(1568), 8192);
            double scale = 1.0; // image pixels per logical pixel
            const double longest = qMax(crop.width(), crop.height());
            if (longest > maxSize)
                scale = maxSize / longest;
            const QSize outSize(qMax(1, qRound(crop.width() * scale)), qMax(1, qRound(crop.height() * scale)));
            if (outSize != image.size())
                image = image.scaled(outSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

            const bool jpeg = args.value(QStringLiteral("format")).toString() == QLatin1StringView("jpeg");
            QByteArray bytes;
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::WriteOnly);
            if (jpeg) {
                image.convertTo(QImage::Format_RGB32);
                image.save(&buffer, "JPEG", qBound(1, args.value(QStringLiteral("quality")).toInt(85), 100));
            } else {
                image.save(&buffer, "PNG");
            }
            if (bytes.isEmpty())
                return ToolResult::error(QStringLiteral("Encoding the image failed"));

            QString mapping;
            if (qFuzzyCompare(scale, 1.0) && crop.topLeft().isNull()) {
                mapping = QStringLiteral("Image pixels are window coordinates.");
            } else {
                mapping = QStringLiteral("Window coordinate = (%1 + px / %2, %3 + py / %2) for image pixel (px, py).")
                              .arg(crop.x()).arg(scale).arg(crop.y());
            }
            return ToolResult()
                .addImage(bytes, jpeg ? QStringLiteral("image/jpeg") : QStringLiteral("image/png"))
                .addText(QStringLiteral("%1, %2x%3 px. %4").arg(what).arg(image.width()).arg(image.height()).arg(mapping));
        });
    }

    // --- object_at ----------------------------------------------------------
    {
        ToolDefinition def;
        def.name = QStringLiteral("object_at");
        def.title = QStringLiteral("Object at point");
        def.description = QStringLiteral("Hit-test: the deepest widget / Qt Quick item at a window coordinate, "
                                         "with its ancestors.");
        def.inputSchema = QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"), QJsonObject{
                {QStringLiteral("window"), prop("string", QStringLiteral("Window id, title or objectName (optional)."))},
                {QStringLiteral("x"), prop("number", QStringLiteral("X in window coordinates."))},
                {QStringLiteral("y"), prop("number", QStringLiteral("Y in window coordinates."))},
            }},
            {QStringLiteral("required"), QJsonArray{QStringLiteral("x"), QStringLiteral("y")}}};
        def.annotations = QJsonObject{{QStringLiteral("readOnlyHint"), true}};
        server.addTool(def, [](const QJsonObject &args) {
            QString error;
            QWindow *window = Gui::findWindow(args.value(QStringLiteral("window")).toString(), &error);
            if (!window)
                return ToolResult::error(error);
            const QPointF pos(args.value(QStringLiteral("x")).toDouble(), args.value(QStringLiteral("y")).toDouble());
            QObject *o = Gui::objectAt(window, pos);
            if (!o) {
                return ToolResult::text(QStringLiteral("Nothing found at (%1, %2) in %3")
                                            .arg(pos.x()).arg(pos.y()).arg(Gui::describeWindow(window)));
}
            QStringList lines{describe(o)};
            for (const QObject *p = o->parent(); p && lines.size() < 30; p = p->parent())
                lines << QStringLiteral("  in ") + describe(p);
            QWindow *w = nullptr;
            QRectF r;
            if (Gui::objectGeometry(o, &w, &r))
                lines.insert(1, QStringLiteral("  geometry in window: %1,%2 %3x%4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()));
            return ToolResult::text(lines.join(QLatin1Char('\n')));
        });
    }
}

void installStandardTools(Server &server)
{
    if (const QtMcp::EventSource *existing = [&]() -> QtMcp::EventSource * {
            for (EventSource *s : server.eventSources()) {
                if (qobject_cast<LogEventSource *>(s))
                    return s;
}
            return nullptr;
        }(); !existing) {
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
}

} // namespace QtMcp
