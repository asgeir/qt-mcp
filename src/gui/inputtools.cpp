/// @file inputtools.cpp
/// @brief Mouse and keyboard injection tools.

// Input injection tools.
//
// Events are fed through the same QPA entry points QtTest uses
// (qt_handleMouseEvent / qt_handleKeyEvent, exported from QtGui), so they go
// through QGuiApplication's normal processing: button state tracking,
// double-click synthesis, enter/leave, popup handling, modal blocking and
// shortcut matching. The functions are not public API but QtTest depends on
// them, which keeps them stable across Qt 6 releases.

#include <qtmcp/guiintegration.h>
#include <qtmcp/guitools.h>
#include <qtmcp/objecttree.h>

#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QWheelEvent>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeySequence>
#include <QtGui/QPointingDevice>
#include <QtGui/QStyleHints>
#include <QtGui/QWindow>

#include <array>

QT_BEGIN_NAMESPACE
/// @brief QtGui entry point used by QtTest: delivers a mouse event synchronously through QGuiApplication.
Q_GUI_EXPORT void qt_handleMouseEvent(QWindow *window, const QPointF &local, const QPointF &global,
                                      Qt::MouseButtons state, Qt::MouseButton button,
                                      QEvent::Type type, Qt::KeyboardModifiers mods, int timestamp);
/// @brief QtGui entry point used by QtTest: delivers a key event synchronously through QGuiApplication (shortcuts included).
Q_GUI_EXPORT void qt_handleKeyEvent(QWindow *w, QEvent::Type t, int k, Qt::KeyboardModifiers mods,
                                    const QString &text, bool autorep, ushort count);
QT_END_NAMESPACE

namespace QtMcp {

using namespace ObjectTree;

namespace {

/// @brief Default time the application gets to react before a tool replies.
constexpr int kDefaultSettleMs = 100;

/// Pointer state shared by all input tools: the buttons currently held and a
/// synthetic, monotonic event clock (like QTest's lastMouseTimestamp).
struct PointerState
{
    Qt::MouseButtons buttons; ///< Buttons currently pressed by the tools.
    int timestamp = 0; ///< Last synthetic event timestamp (ms).
    QElapsedTimer clock; ///< Keeps synthetic timestamps at or after real time.
};

/// @brief The process-wide pointer state.
PointerState &pointer()
{
    static PointerState s;
    return s;
}

/// @brief Advances the synthetic clock by at least @p delta ms and returns it.
int nextTimestamp(int delta = 10)
{
    PointerState &p = pointer();
    if (!p.clock.isValid())
        p.clock.start();
    p.timestamp = qMax(p.timestamp + delta, static_cast<int>(p.clock.elapsed()));
    return p.timestamp;
}

/// @brief A JSON Schema property of @p type.
QJsonObject prop(const char *type, const QString &description)
{
    return QJsonObject{{QStringLiteral("type"), QString::fromLatin1(type)},
                       {QStringLiteral("description"), description}};
}

/// @brief Schema properties shared by the pointer tools: window, object, x, y.
QJsonObject targetProperties()
{
    return QJsonObject{
        {QStringLiteral("window"), prop("string", QStringLiteral("Window id, title or objectName (default: focused/main window)."))},
        {QStringLiteral("object"), prop("string", QStringLiteral(
             "Object spec to target instead of coordinates, e.g. 'QPushButton[text=OK]' or an '@0x..' id. "
             "With x/y, those are relative to the object's top-left corner; otherwise its center is used."))},
        {QStringLiteral("x"), prop("number", QStringLiteral("X in window coordinates (logical pixels)."))},
        {QStringLiteral("y"), prop("number", QStringLiteral("Y in window coordinates (logical pixels)."))},
    };
}

/// @brief Schema of the modifiers argument.
QJsonObject modifiersProperty()
{
    return QJsonObject{
        {QStringLiteral("type"), QStringLiteral("array")},
        {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                              {QStringLiteral("enum"), QJsonArray{QStringLiteral("shift"), QStringLiteral("ctrl"),
                                                                                  QStringLiteral("alt"), QStringLiteral("meta")}}}},
        {QStringLiteral("description"), QStringLiteral("Keyboard modifiers held during the action. "
                                                       "'ctrl' is Qt's ControlModifier (Command on macOS).")}};
}

/// @brief Schema of the settleMs argument.
QJsonObject settleProperty()
{
    return prop("integer", QStringLiteral("Milliseconds to let the application process the input before "
                                          "replying (default %1).").arg(kDefaultSettleMs));
}

/// @brief Parses a modifiers array ("shift", "ctrl"/"control", "alt", "meta").
Qt::KeyboardModifiers parseModifiers(const QJsonValue &v)
{
    Qt::KeyboardModifiers mods;
    for (const auto &m : v.toArray()) {
        const QString s = m.toString().toLower();
        if (s == QLatin1StringView("shift")) mods |= Qt::ShiftModifier;
        else if (s == QLatin1StringView("ctrl") || s == QLatin1StringView("control")) mods |= Qt::ControlModifier;
        else if (s == QLatin1StringView("alt")) mods |= Qt::AltModifier;
        else if (s == QLatin1StringView("meta")) mods |= Qt::MetaModifier;
    }
    return mods;
}

/// @brief Parses a button name (default "left"); std::nullopt if unknown.
std::optional<Qt::MouseButton> parseButton(const QJsonValue &v)
{
    const QString s = v.toString(QStringLiteral("left")).toLower();
    if (s == QLatin1StringView("left")) return Qt::LeftButton;
    if (s == QLatin1StringView("right")) return Qt::RightButton;
    if (s == QLatin1StringView("middle")) return Qt::MiddleButton;
    if (s == QLatin1StringView("back")) return Qt::BackButton;
    if (s == QLatin1StringView("forward")) return Qt::ForwardButton;
    return std::nullopt;
}

/// @brief A resolved pointer target.
struct Target
{
    QPointer<QWindow> window; ///< Window that receives the events.
    QPointF pos; ///< Position in window coordinates.
    QString description; ///< Targeted object, if one was given.
};

/// @brief Resolves {window, object, x, y} (or the "to" variants via the key arguments) to a window and point inside it.
///
/// Resolves window + position from {window, object, x, y} (prefix allows
/// "to" variants: toObject, toX, toY).
std::optional<Target> resolveTarget(const QJsonObject &args, QString *error,
                                    const QString &objectKey = QStringLiteral("object"),
                                    const QString &xKey = QStringLiteral("x"),
                                    const QString &yKey = QStringLiteral("y"))
{
    Target t;
    const bool hasX = args.contains(xKey);
    const bool hasY = args.contains(yKey);
    if (hasX != hasY) {
        *error = QStringLiteral("Give both '%1' and '%2'").arg(xKey, yKey);
        return std::nullopt;
    }
    const QPointF xy(args.value(xKey).toDouble(), args.value(yKey).toDouble());

    if (args.contains(objectKey)) {
        QObject *o = find(args.value(objectKey).toString(), error);
        if (!o)
            return std::nullopt;
        QWindow *w = nullptr;
        QRectF rect;
        if (!Gui::objectGeometry(o, &w, &rect) || !w) {
            *error = QStringLiteral("%1 is not shown in a window").arg(describe(o));
            return std::nullopt;
        }
        t.window = w;
        t.pos = hasX ? rect.topLeft() + xy : rect.center();
        t.description = describe(o);
    } else {
        if (!hasX) {
            *error = QStringLiteral("Give '%1' or '%2'/'%3'").arg(objectKey, xKey, yKey);
            return std::nullopt;
        }
        QWindow *w = Gui::findWindow(args.value(QStringLiteral("window")).toString(), error);
        if (!w)
            return std::nullopt;
        t.window = w;
        t.pos = xy;
    }

    if (!t.window->isVisible()) {
        *error = QStringLiteral("%1 is not visible").arg(Gui::describeWindow(t.window));
        return std::nullopt;
    }
    const QRectF bounds(QPointF(0, 0), QSizeF(t.window->size()));
    if (!bounds.contains(t.pos)) {
        *error = QStringLiteral("Point (%1, %2) is outside %3 (size %4x%5)")
                     .arg(t.pos.x()).arg(t.pos.y()).arg(Gui::describeWindow(t.window))
                     .arg(t.window->width()).arg(t.window->height());
        return std::nullopt;
    }
    return t;
}

/// @brief Delivers one mouse event and tracks the pressed buttons.
void mouse(QWindow *w, QEvent::Type type, const QPointF &pos, Qt::MouseButton button,
           Qt::KeyboardModifiers mods, int delta = 10)
{
    if (!w)
        return;
    if (type == QEvent::MouseButtonPress) {
        pointer().buttons |= button;
    } else if (type == QEvent::MouseButtonRelease) {
        pointer().buttons &= ~button;
}
    qt_handleMouseEvent(w, pos, w->mapToGlobal(pos), pointer().buttons,
                        type == QEvent::MouseMove ? Qt::NoButton : button, type, mods, nextTimestamp(delta));
}

/// @brief Describes the object at @p pos (or the window).
QString hitDescription(QWindow *w, const QPointF &pos)
{
    if (!w)
        return QStringLiteral("(window closed)");
    if (const QObject *o = Gui::objectAt(w, pos))
        return describe(o);
    return Gui::describeWindow(w);
}

/// @brief describeWindow(), or "(window closed)" for a null window.
QString windowText(QWindow *w)
{
    return w ? Gui::describeWindow(w) : QStringLiteral("(window closed)");
}

/// @brief "(x, y) in <window>".
QString pointText(const Target &t)
{
    return QStringLiteral("(%1, %2) in %3").arg(t.pos.x()).arg(t.pos.y()).arg(windowText(t.window));
}

/// @brief Finishes @p call after its settleMs, with the text @p summary returns at that point.
///
/// Finishes the call after the application had `settle` ms to react, with a
/// summary computed at that point.
void finishAfterSettle(const ToolCall &call, std::function<QString()> summary)
{
    const int settle = qBound(0, call.arguments().value(QStringLiteral("settleMs")).toInt(kDefaultSettleMs), 10000);
    QTimer::singleShot(settle, call.context(), [call, summary = std::move(summary)] {
        call.finish(ToolResult::text(summary()));
    });
}

/// @brief "Focus: <object>" for the current focus object.
QString focusSummary()
{
    const QObject *f = QGuiApplication::focusObject();
    return f ? QStringLiteral("Focus: ") + describe(f) : QStringLiteral("Focus: none");
}

// --- keyboard helpers ------------------------------------------------------

/// @brief The text a key press produces (empty with Ctrl/Alt/Meta or for non-printing keys).
QString textForKey(int key, Qt::KeyboardModifiers mods)
{
    if (mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
        return {};
    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter: return QStringLiteral("\r");
    case Qt::Key_Tab: return QStringLiteral("\t");
    case Qt::Key_Space: return QStringLiteral(" ");
    default: break;
    }
    if (key >= 0x21 && key < 0x7f) {
        const QChar c(key);
        if (c.isLetter())
            return (mods & Qt::ShiftModifier) ? QString(c.toUpper()) : QString(c.toLower());
        return {c};
    }
    if (key >= 0xa0 && key < 0x01000000) {
        // Qt key codes for letters are upper case; the text follows Shift.
        const auto ucs = static_cast<char32_t>(key);
        const QString s = QString::fromUcs4(&ucs, 1);
        return (mods & Qt::ShiftModifier) ? s.toUpper() : s.toLower();
    }
    return {};
}

/// @brief Delivers one key event to @p w (if it still exists).
void sendKey(QWindow *w, QEvent::Type type, int key, Qt::KeyboardModifiers mods, const QString &text)
{
    if (w)
        qt_handleKeyEvent(w, type, key, mods, text, false, 1);
}

/// Press modifiers, key, release key, release modifiers (as QTest does).
void keyClick(QWindow *w, int key, Qt::KeyboardModifiers mods, const QString &text)
{
    const QPointer<QWindow> win(w);
    Qt::KeyboardModifiers held;
    static constexpr std::array<std::pair<Qt::KeyboardModifier, int>, 4> order{{
        {Qt::ShiftModifier, Qt::Key_Shift}, {Qt::ControlModifier, Qt::Key_Control},
        {Qt::AltModifier, Qt::Key_Alt}, {Qt::MetaModifier, Qt::Key_Meta}}};
    for (const auto &[mod, modKey] : order) {
        if (mods & mod) {
            sendKey(win, QEvent::KeyPress, modKey, held, {});
            held |= mod;
        }
    }
    sendKey(win, QEvent::KeyPress, key, mods, text);
    sendKey(win, QEvent::KeyRelease, key, mods, text);
    for (auto it = order.crbegin(); it != order.crend(); ++it) {
        if (mods & it->first) {
            held &= ~it->first;
            sendKey(win, QEvent::KeyRelease, it->second, held, {});
        }
    }
}

/// If an object is given, give it keyboard focus (QWidget::setFocus or
/// QQuickItem::forceActiveFocus) and return its window.
QWindow *keyboardTarget(const QJsonObject &args, QString *error)
{
    if (args.contains(QStringLiteral("object"))) {
        QObject *o = find(args.value(QStringLiteral("object")).toString(), error);
        if (!o)
            return nullptr;
        QWindow *w = nullptr;
        QRectF rect;
        if (!Gui::objectGeometry(o, &w, &rect) || !w) {
            *error = QStringLiteral("%1 is not shown in a window").arg(describe(o));
            return nullptr;
        }
        const QMetaObject *mo = o->metaObject();
        if (mo->indexOfMethod("forceActiveFocus()") >= 0) {
            QMetaObject::invokeMethod(o, "forceActiveFocus");
        } else if (mo->indexOfMethod("setFocus()") >= 0) {
            QMetaObject::invokeMethod(o, "setFocus");
}
        return w;
    }
    return Gui::findWindow(args.value(QStringLiteral("window")).toString(), error);
}

/// Sends `text` as key events and finishes the call after settling.
void typeText(const ToolCall &call, const QPointer<QWindow> &w, const QString &text)
{
    int typed = 0;
    for (qsizetype i = 0; i < text.size() && w; ++i) {
        QString chunk(text.at(i));
        if (text.at(i).isHighSurrogate() && i + 1 < text.size())
            chunk += text.at(++i);
        const QChar c = chunk.at(0);
        int key = Qt::Key_unknown;
        Qt::KeyboardModifiers mods;
        QString eventText = chunk;
        if (c == QLatin1Char('\n') || c == QLatin1Char('\r')) {
            key = Qt::Key_Return;
            eventText = QStringLiteral("\r");
        } else if (c == QLatin1Char('\t')) {
            key = Qt::Key_Tab;
        } else if (c == QLatin1Char(' ')) {
            key = Qt::Key_Space;
        } else if (chunk.size() == 1) {
            key = c.toUpper().unicode();
            if (c.isLetter() && c.isUpper())
                mods = Qt::ShiftModifier;
        }
        sendKey(w, QEvent::KeyPress, key, mods, eventText);
        sendKey(w, QEvent::KeyRelease, key, mods, eventText);
        ++typed;
    }
    const QString where = windowText(w);
    finishAfterSettle(call, [typed, where] {
        return QStringLiteral("Typed %1 character(s) in %2. %3").arg(typed).arg(where, focusSummary());
    });
}

/// Keyboard events only reach Qt Quick's focus item while its window is
/// active (Qt Widgets does not care), so activate the target window first and
/// give the platform up to kActivationTimeoutMs to do it.
constexpr int kActivationTimeoutMs = 500;

/// @brief Runs @p action once @p window is active (or the activation timeout passed).
void whenActive(const ToolCall &call, const QPointer<QWindow> &window, const std::function<void()> &action)
{
    if (!window || window->isActive()) {
        action();
        return;
    }
    window->requestActivate();
    auto *poll = new QTimer(call.context());
    auto *elapsed = new QElapsedTimer;
    elapsed->start();
    QObject::connect(poll, &QTimer::destroyed, [elapsed] { delete elapsed; });
    QObject::connect(poll, &QTimer::timeout, poll, [poll, window, elapsed, action] {
        if (window && !window->isActive() && !elapsed->hasExpired(kActivationTimeoutMs))
            return;
        poll->stop();
        action();
    });
    poll->start(5);
}

} // namespace

void installInputTools(Server &server)
{
    server.appendInstructions(QStringLiteral(
        "Input tools inject synthetic mouse and keyboard events into the application. After acting, "
        "check the result with screenshot, object_inspect or events_read rather than assuming it worked."));

    // --- mouse_click ----------------------------------------------------------
    {
        QJsonObject props = targetProperties();
        props.insert(QStringLiteral("button"), QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("enum"), QJsonArray{QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("middle"),
                                                QStringLiteral("back"), QStringLiteral("forward")}},
            {QStringLiteral("description"), QStringLiteral("Mouse button (default left).")}});
        props.insert(QStringLiteral("count"), prop("integer", QStringLiteral("1 = click, 2 = double-click, 3 = triple-click (default 1).")));
        props.insert(QStringLiteral("modifiers"), modifiersProperty());
        props.insert(QStringLiteral("settleMs"), settleProperty());

        ToolDefinition def;
        def.name = QStringLiteral("mouse_click");
        def.title = QStringLiteral("Click");
        def.description = QStringLiteral("Click (or double-click) at a window coordinate or on an object. "
                                         "Reports what was under the pointer.");
        def.inputSchema = QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                      {QStringLiteral("properties"), props}};
        server.addAsyncTool(def, [](const ToolCall &call) {
            const QJsonObject args = call.arguments();
            QString error;
            const auto target = resolveTarget(args, &error);
            if (!target)
                 { call.fail(error); return;
}
            const auto button = parseButton(args.value(QStringLiteral("button")));
            if (!button)
                 { call.fail(QStringLiteral("Unknown button")); return;
}
            const Qt::KeyboardModifiers mods = parseModifiers(args.value(QStringLiteral("modifiers")));
            const int count = qBound(1, args.value(QStringLiteral("count")).toInt(1), 3);
            const QString hit = hitDescription(target->window, target->pos);

            QWindow *w = target->window;
            const int dblInterval = QGuiApplication::styleHints()->mouseDoubleClickInterval();
            mouse(w, QEvent::MouseMove, target->pos, Qt::NoButton, mods, dblInterval + 1);
            for (int i = 0; i < count; ++i) {
                mouse(target->window, QEvent::MouseButtonPress, target->pos, *button, mods);
                mouse(target->window, QEvent::MouseButtonRelease, target->pos, *button, mods);
            }
            nextTimestamp(dblInterval + 1); // never merge with the next click

            static const std::array<QString, 3> verbs{QStringLiteral("Clicked"), QStringLiteral("Double-clicked"),
                                                      QStringLiteral("Triple-clicked")};
            const QString &what = verbs.at(static_cast<std::size_t>(count - 1));
            const Target& t = *target;
            finishAfterSettle(call, [what, t, hit] {
                return QStringLiteral("%1 at %2 on %3").arg(what, pointText(t), hit);
            });
        });
    }

    // --- mouse_move -----------------------------------------------------------
    {
        QJsonObject props = targetProperties();
        props.insert(QStringLiteral("modifiers"), modifiersProperty());
        props.insert(QStringLiteral("settleMs"), settleProperty());

        ToolDefinition def;
        def.name = QStringLiteral("mouse_move");
        def.title = QStringLiteral("Move pointer");
        def.description = QStringLiteral("Move the mouse pointer (hover) to a window coordinate or object. "
                                         "Buttons pressed by earlier tools stay pressed.");
        def.inputSchema = QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                      {QStringLiteral("properties"), props}};
        server.addAsyncTool(def, [](const ToolCall &call) {
            const QJsonObject args = call.arguments();
            QString error;
            const auto target = resolveTarget(args, &error);
            if (!target)
                 { call.fail(error); return;
}
            mouse(target->window, QEvent::MouseMove, target->pos, Qt::NoButton,
                  parseModifiers(args.value(QStringLiteral("modifiers"))));
            const Target& t = *target;
            finishAfterSettle(call, [t] {
                return QStringLiteral("Pointer at %1 over %2").arg(pointText(t), hitDescription(t.window, t.pos));
            });
        });
    }

    // --- mouse_drag -----------------------------------------------------------
    {
        QJsonObject props = targetProperties();
        props.insert(QStringLiteral("toObject"), prop("string", QStringLiteral("Object spec of the drop target (center).")));
        props.insert(QStringLiteral("toX"), prop("number", QStringLiteral("End X in window coordinates.")));
        props.insert(QStringLiteral("toY"), prop("number", QStringLiteral("End Y in window coordinates.")));
        props.insert(QStringLiteral("button"), QJsonObject{
            {QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("enum"), QJsonArray{QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("middle")}},
            {QStringLiteral("description"), QStringLiteral("Mouse button (default left).")}});
        props.insert(QStringLiteral("steps"), prop("integer", QStringLiteral("Intermediate move events (default 10).")));
        props.insert(QStringLiteral("modifiers"), modifiersProperty());
        props.insert(QStringLiteral("settleMs"), settleProperty());

        ToolDefinition def;
        def.name = QStringLiteral("mouse_drag");
        def.title = QStringLiteral("Drag");
        def.description = QStringLiteral(
            "Press at a start point, move to an end point in steps, and release. For sliders, "
            "scrollbars, splitters, selections and item dragging within the application. Native "
            "drag-and-drop (QDrag) is not supported. Both points must be in the same window.");
        def.inputSchema = QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                      {QStringLiteral("properties"), props}};
        server.addAsyncTool(def, [](const ToolCall &call) {
            const QJsonObject args = call.arguments();
            QString error;
            const auto from = resolveTarget(args, &error);
            if (!from)
                 { call.fail(error); return;
}
            QJsonObject toArgs = args;
            toArgs.insert(QStringLiteral("window"), Gui::describeWindow(from->window).section(QLatin1Char(' '), 0, 0));
            const auto to = resolveTarget(toArgs, &error, QStringLiteral("toObject"), QStringLiteral("toX"), QStringLiteral("toY"));
            if (!to)
                 { call.fail(error); return;
}
            if (to->window != from->window)
                 { call.fail(QStringLiteral("Start and end are in different windows")); return;
}
            const auto button = parseButton(args.value(QStringLiteral("button")));
            if (!button)
                 { call.fail(QStringLiteral("Unknown button")); return;
}
            const Qt::KeyboardModifiers mods = parseModifiers(args.value(QStringLiteral("modifiers")));
            const int steps = qBound(1, args.value(QStringLiteral("steps")).toInt(10), 200);

            const QPointer<QWindow> w = from->window;
            const int dblInterval = QGuiApplication::styleHints()->mouseDoubleClickInterval();
            mouse(w, QEvent::MouseMove, from->pos, Qt::NoButton, mods, dblInterval + 1);
            mouse(w, QEvent::MouseButtonPress, from->pos, *button, mods);
            for (int i = 1; i <= steps; ++i) {
                const QPointF p = from->pos + (to->pos - from->pos) * (static_cast<double>(i) / steps);
                mouse(w, QEvent::MouseMove, p, Qt::NoButton, mods, 16);
            }
            mouse(w, QEvent::MouseButtonRelease, to->pos, *button, mods);
            nextTimestamp(dblInterval + 1);

            finishAfterSettle(call, [a = *from, b = *to] {
                return QStringLiteral("Dragged from (%1, %2) to (%3, %4) in %5; now over %6")
                    .arg(a.pos.x()).arg(a.pos.y()).arg(b.pos.x()).arg(b.pos.y())
                    .arg(windowText(b.window), hitDescription(b.window, b.pos));
            });
        });
    }

    // --- mouse_scroll ---------------------------------------------------------
    {
        QJsonObject props = targetProperties();
        props.insert(QStringLiteral("deltaY"), prop("number", QStringLiteral("Wheel notches; positive scrolls down (default 0).")));
        props.insert(QStringLiteral("deltaX"), prop("number", QStringLiteral("Wheel notches; positive scrolls right (default 0).")));
        props.insert(QStringLiteral("modifiers"), modifiersProperty());
        props.insert(QStringLiteral("settleMs"), settleProperty());

        ToolDefinition def;
        def.name = QStringLiteral("mouse_scroll");
        def.title = QStringLiteral("Scroll");
        def.description = QStringLiteral("Turn the mouse wheel over a window coordinate or object.");
        def.inputSchema = QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                      {QStringLiteral("properties"), props}};
        server.addAsyncTool(def, [](const ToolCall &call) {
            const QJsonObject args = call.arguments();
            QString error;
            const auto target = resolveTarget(args, &error);
            if (!target)
                 { call.fail(error); return;
}
            const QPoint angle(qRound(-args.value(QStringLiteral("deltaX")).toDouble() * 120),
                               qRound(-args.value(QStringLiteral("deltaY")).toDouble() * 120));
            if (angle.isNull())
                 { call.fail(QStringLiteral("Give a non-zero deltaX or deltaY")); return;
}
            const Qt::KeyboardModifiers mods = parseModifiers(args.value(QStringLiteral("modifiers")));
            QWindow *w = target->window;
            mouse(w, QEvent::MouseMove, target->pos, Qt::NoButton, mods);
            QWheelEvent ev(target->pos, w->mapToGlobal(target->pos), QPoint(), angle, pointer().buttons, mods,
                           Qt::NoScrollPhase, false, Qt::MouseEventSynthesizedByApplication);
            ev.setTimestamp(static_cast<ulong>(nextTimestamp()));
            QCoreApplication::sendEvent(w, &ev);
            const Target& t = *target;
            finishAfterSettle(call, [t, angle] {
                return QStringLiteral("Scrolled (%1, %2) notches at %3 over %4")
                    .arg(-angle.x() / 120.0).arg(-angle.y() / 120.0).arg(pointText(t), hitDescription(t.window, t.pos));
            });
        });
    }

    // --- key_press ------------------------------------------------------------
    {
        ToolDefinition def;
        def.name = QStringLiteral("key_press");
        def.title = QStringLiteral("Press keys");
        def.description = QStringLiteral(
            "Press a key or key combination, in QKeySequence portable syntax: 'Return', 'Escape', 'Tab', "
            "'Backspace', 'Delete', 'Up', 'PgDown', 'F5', 'Ctrl+S', 'Shift+Tab', 'Ctrl+Shift+Z', or a "
            "comma-separated sequence like 'Ctrl+K, Ctrl+C'. 'Ctrl' means Qt's ControlModifier, which is "
            "Command on macOS, so it matches the application's shortcuts. Shortcuts are honored. "
            "Keys go to the focused object of the target window.");
        def.inputSchema = QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"), QJsonObject{
                {QStringLiteral("keys"), prop("string", QStringLiteral("Key sequence."))},
                {QStringLiteral("repeat"), prop("integer", QStringLiteral("Press the sequence this many times (default 1)."))},
                {QStringLiteral("window"), prop("string", QStringLiteral("Window id, title or objectName (default: focused/main window)."))},
                {QStringLiteral("object"), prop("string", QStringLiteral("Object spec to give focus to first (optional)."))},
                {QStringLiteral("settleMs"), settleProperty()},
            }},
            {QStringLiteral("required"), QJsonArray{QStringLiteral("keys")}}};
        server.addAsyncTool(def, [](const ToolCall &call) {
            const QJsonObject args = call.arguments();
            const QString keys = args.value(QStringLiteral("keys")).toString();
            const QKeySequence seq = QKeySequence::fromString(keys, QKeySequence::PortableText);
            bool valid = !seq.isEmpty();
            for (int i = 0; i < seq.count(); ++i) {
                // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access): QKeySequence has no at(); i < count()
                valid = valid && seq[i].key() != Qt::Key_unknown;
            }
            if (!valid)
                 { call.fail(QStringLiteral("Cannot parse key sequence '%1'").arg(keys)); return;
}
            QString error;
            const QPointer<QWindow> w = keyboardTarget(args, &error);
            if (!w)
                 { call.fail(error); return;
}
            const int repeat = qBound(1, args.value(QStringLiteral("repeat")).toInt(1), 100);
            whenActive(call, w, [call, w, seq, repeat] {
                for (int r = 0; r < repeat && w; ++r) {
                    for (int i = 0; i < seq.count() && w; ++i) {
                        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access): QKeySequence has no at(); i < count()
                        const QKeyCombination kc = seq[i];
                        keyClick(w, static_cast<int>(kc.key()), kc.keyboardModifiers(),
                                 textForKey(static_cast<int>(kc.key()), kc.keyboardModifiers()));
                    }
                }
                const QString pressed = seq.toString(QKeySequence::PortableText);
                const QString where = windowText(w);
                finishAfterSettle(call, [pressed, where, repeat] {
                    return QStringLiteral("Pressed %1%2 in %3. %4")
                        .arg(pressed, repeat > 1 ? QStringLiteral(" x%1").arg(repeat) : QString(), where, focusSummary());
                });
            });
        });
    }

    // --- type_text ------------------------------------------------------------
    {
        ToolDefinition def;
        def.name = QStringLiteral("type_text");
        def.title = QStringLiteral("Type text");
        def.description = QStringLiteral(
            "Type text into the focused object as individual key events ('\\n' presses Return, "
            "'\\t' Tab). Pass 'object' to focus a field first.");
        def.inputSchema = QJsonObject{
            {QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"), QJsonObject{
                {QStringLiteral("text"), prop("string", QStringLiteral("Text to type."))},
                {QStringLiteral("window"), prop("string", QStringLiteral("Window id, title or objectName (default: focused/main window)."))},
                {QStringLiteral("object"), prop("string", QStringLiteral("Object spec to give focus to first (optional)."))},
                {QStringLiteral("settleMs"), settleProperty()},
            }},
            {QStringLiteral("required"), QJsonArray{QStringLiteral("text")}}};
        server.addAsyncTool(def, [](const ToolCall &call) {
            const QJsonObject args = call.arguments();
            const QString text = args.value(QStringLiteral("text")).toString();
            QString error;
            const QPointer<QWindow> w = keyboardTarget(args, &error);
            if (!w)
                 { call.fail(error); return;
}
            whenActive(call, w, [call, w, text] { typeText(call, w, text); });
        });
    }
}

} // namespace QtMcp
