/// @file inputtools.cpp
/// @brief Mouse and keyboard injection tools.

// Events are fed through the same QPA entry points QtTest uses
// (qt_handleMouseEvent / qt_handleKeyEvent, exported from QtGui), so they go
// through QGuiApplication's normal processing: button state tracking,
// double-click synthesis, enter/leave, popup handling, modal blocking and
// shortcut matching. The functions are not public API but QtTest depends on
// them, which keeps them stable across Qt 6 releases.

#include <qtmcp/guiintegration.h>
#include <qtmcp/guitools.h>
#include <qtmcp/objecttree.h>
#include <qtmcp/schema.h>

#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeySequence>
#include <QtGui/QPointingDevice>
#include <QtGui/QStyleHints>
#include <QtGui/QWheelEvent>
#include <QtGui/QWindow>

#include <array>
#include <climits>
#include <cmath>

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

/// @brief Largest wheel movement mouse_scroll accepts, in notches per axis.
constexpr double kMaxScrollNotches = 1000;

/// @brief Angle delta of one wheel notch (1/8 degree units, as Qt reports it).
constexpr int kAnglePerNotch = 120;

/// @brief Pointer state shared by all input tools: the buttons currently held
///        and a synthetic, monotonic event clock (like QTest's lastMouseTimestamp).
struct PointerState
{
    Qt::MouseButtons buttons; ///< Buttons currently pressed by the tools.
    qint64 timestamp = 0;     ///< Last synthetic event time (ms); 64-bit so it never overflows.
    QElapsedTimer clock;      ///< Keeps synthetic timestamps at or after real time.
};

/// @brief The process-wide pointer state.
PointerState &pointer()
{
    static PointerState s;
    return s;
}

/// @brief Advances the synthetic clock by at least @p delta ms and returns it as an event timestamp.
///
/// The clock is kept in 64 bits; event timestamps are `int`, so the value
/// wraps to 0 after about 24.8 days. Qt compares timestamps as unsigned
/// differences, so the wrap at worst prevents one double click.
int nextTimestamp(int delta = 10)
{
    PointerState &p = pointer();
    if (!p.clock.isValid())
        p.clock.start();
    p.timestamp = qMax(p.timestamp + delta, p.clock.elapsed());
    return static_cast<int>(p.timestamp % (qint64{INT_MAX} + 1));
}

// --- schemas ---------------------------------------------------------------

/// @brief Schema of the settleMs argument.
QJsonObject settleProperty()
{
    return Schema::property("integer", QStringLiteral("Milliseconds to let the application process the input before "
                                                      "replying (default %1).").arg(kDefaultSettleMs));
}

/// @brief Schema of the modifiers argument.
QJsonObject modifiersProperty()
{
    return Schema::arrayProperty(
        Schema::enumProperty({QStringLiteral("shift"), QStringLiteral("ctrl"), QStringLiteral("alt"), QStringLiteral("meta")},
                             QStringLiteral("A modifier.")),
        QStringLiteral("Keyboard modifiers held during the action. 'ctrl' is Qt's ControlModifier (Command on macOS)."));
}

/// @brief The argument schema of a pointer tool: window, object, x, y, modifiers, settleMs, plus @p extra.
QJsonObject pointerSchema(const QJsonObject &extra)
{
    QJsonObject props{
        {QStringLiteral("window"), Schema::property("string", QStringLiteral("Window id, title or objectName (default: focused/main window)."))},
        {QStringLiteral("object"), Schema::property("string", QStringLiteral(
             "Object spec to target instead of coordinates, e.g. 'QPushButton[text=OK]' or an '@0x..' id. "
             "With x/y, those are relative to the object's top-left corner; otherwise its center is used."))},
        {QStringLiteral("x"), Schema::property("number", QStringLiteral("X in window coordinates (logical pixels)."))},
        {QStringLiteral("y"), Schema::property("number", QStringLiteral("Y in window coordinates (logical pixels)."))},
        {QStringLiteral("modifiers"), modifiersProperty()},
        {QStringLiteral("settleMs"), settleProperty()},
    };
    for (auto it = extra.begin(); it != extra.end(); ++it)
        props.insert(it.key(), it.value());
    return Schema::object(props);
}

/// @brief The argument schema of a keyboard tool: @p main (required), window, object, settleMs, plus @p extra.
QJsonObject keyboardSchema(const QString &main, const QJsonObject &mainProperty, const QJsonObject &extra = {})
{
    QJsonObject props{
        {main, mainProperty},
        {QStringLiteral("window"), Schema::property("string", QStringLiteral("Window id, title or objectName (default: focused/main window)."))},
        {QStringLiteral("object"), Schema::property("string", QStringLiteral("Object spec to give focus to first (optional)."))},
        {QStringLiteral("settleMs"), settleProperty()},
    };
    for (auto it = extra.begin(); it != extra.end(); ++it)
        props.insert(it.key(), it.value());
    return Schema::object(props, {main});
}

// --- argument parsing ------------------------------------------------------

/// @brief Parses a modifiers array ("shift", "ctrl"/"control", "alt", "meta").
Qt::KeyboardModifiers parseModifiers(const QJsonValue &v)
{
    static const std::array<std::pair<QLatin1StringView, Qt::KeyboardModifier>, 5> names{{
        {QLatin1StringView("shift"), Qt::ShiftModifier}, {QLatin1StringView("ctrl"), Qt::ControlModifier},
        {QLatin1StringView("control"), Qt::ControlModifier}, {QLatin1StringView("alt"), Qt::AltModifier},
        {QLatin1StringView("meta"), Qt::MetaModifier}}};
    Qt::KeyboardModifiers mods;
    for (const auto &m : v.toArray()) {
        const QString s = m.toString().toLower();
        for (const auto &[name, mod] : names) {
            if (s == name)
                mods |= mod;
        }
    }
    return mods;
}

/// @brief Parses a button name (default "left"); std::nullopt if unknown.
std::optional<Qt::MouseButton> parseButton(const QJsonValue &v)
{
    static const std::array<std::pair<QLatin1StringView, Qt::MouseButton>, 5> names{{
        {QLatin1StringView("left"), Qt::LeftButton}, {QLatin1StringView("right"), Qt::RightButton},
        {QLatin1StringView("middle"), Qt::MiddleButton}, {QLatin1StringView("back"), Qt::BackButton},
        {QLatin1StringView("forward"), Qt::ForwardButton}}};
    const QString s = v.toString(QStringLiteral("left")).toLower();
    for (const auto &[name, button] : names) {
        if (s == name)
            return button;
    }
    return std::nullopt;
}

/// @brief A resolved pointer target.
struct Target
{
    QPointer<QWindow> window; ///< Window that receives the events.
    QPointF pos;              ///< Position in window coordinates.
    QString description;      ///< Targeted object, if one was given.
};

/// @brief Keys naming a target in a tool's arguments: {object, x, y} or {toObject, toX, toY}.
struct TargetKeys
{
    QString object = QStringLiteral("object"); ///< Key of the object spec.
    QString x = QStringLiteral("x");           ///< Key of the X coordinate.
    QString y = QStringLiteral("y");           ///< Key of the Y coordinate.
};

/// @brief Resolves the object named by @p spec to its window and on-screen rectangle.
/// @return The window, or nullptr with @p error set.
QWindow *objectWindow(const QString &spec, QRectF *rect, QString *description, QString *error)
{
    QObject *o = find(spec, error);
    if (!o)
        return nullptr;
    QWindow *w = nullptr;
    if (!Gui::objectGeometry(o, &w, rect) || !w) {
        *error = QStringLiteral("%1 is not shown in a window").arg(describe(o));
        return nullptr;
    }
    *description = describe(o);
    return w;
}

/// @brief Checks that @p t is a visible window and a point inside it.
bool checkTarget(const Target &t, QString *error)
{
    if (!t.window->isVisible()) {
        *error = QStringLiteral("%1 is not visible").arg(Gui::describeWindow(t.window));
        return false;
    }
    const QRectF bounds(QPointF(0, 0), QSizeF(t.window->size()));
    if (!bounds.contains(t.pos)) {
        *error = QStringLiteral("Point (%1, %2) is outside %3 (size %4x%5)")
                     .arg(t.pos.x()).arg(t.pos.y()).arg(Gui::describeWindow(t.window))
                     .arg(t.window->width()).arg(t.window->height());
        return false;
    }
    return true;
}

/// @brief Resolves {window, object, x, y} (or the keys in @p keys) to a window and a point inside it.
///
/// With an object, x/y are relative to its top-left corner, and its center is
/// used without them. Without an object, x/y are window coordinates in the
/// "window" argument's window.
std::optional<Target> resolveTarget(const QJsonObject &args, QString *error, const TargetKeys &keys = {})
{
    const bool hasX = args.contains(keys.x);
    if (hasX != args.contains(keys.y)) {
        *error = QStringLiteral("Give both '%1' and '%2'").arg(keys.x, keys.y);
        return std::nullopt;
    }
    const QPointF xy(args.value(keys.x).toDouble(), args.value(keys.y).toDouble());

    Target t;
    if (args.contains(keys.object)) {
        QRectF rect;
        t.window = objectWindow(args.value(keys.object).toString(), &rect, &t.description, error);
        if (!t.window)
            return std::nullopt;
        t.pos = hasX ? rect.topLeft() + xy : rect.center();
    } else {
        if (!hasX) {
            *error = QStringLiteral("Give '%1' or '%2'/'%3'").arg(keys.object, keys.x, keys.y);
            return std::nullopt;
        }
        t.window = Gui::findWindow(args.value(QStringLiteral("window")).toString(), error);
        if (!t.window)
            return std::nullopt;
        t.pos = xy;
    }
    if (!checkTarget(t, error))
        return std::nullopt;
    return t;
}

// --- event delivery and replies --------------------------------------------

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
/// The summary is computed after the wait, so it reports the application's
/// state after it reacted (and must cope with windows that closed meanwhile).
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

// --- mouse tools -------------------------------------------------------------

/// @brief The mouse_click tool.
void mouseClick(const ToolCall &call)
{
    const QJsonObject args = call.arguments();
    QString error;
    const auto target = resolveTarget(args, &error);
    if (!target) {
        call.fail(error);
        return;
    }
    const auto button = parseButton(args.value(QStringLiteral("button")));
    if (!button) {
        call.fail(QStringLiteral("Unknown button"));
        return;
    }
    const Qt::KeyboardModifiers mods = parseModifiers(args.value(QStringLiteral("modifiers")));
    const int count = qBound(1, args.value(QStringLiteral("count")).toInt(1), 3);
    const QString hit = hitDescription(target->window, target->pos);

    const int dblInterval = QGuiApplication::styleHints()->mouseDoubleClickInterval();
    mouse(target->window, QEvent::MouseMove, target->pos, Qt::NoButton, mods, dblInterval + 1);
    for (int i = 0; i < count; ++i) {
        mouse(target->window, QEvent::MouseButtonPress, target->pos, *button, mods);
        mouse(target->window, QEvent::MouseButtonRelease, target->pos, *button, mods);
    }
    nextTimestamp(dblInterval + 1); // never merge with the next click

    static const std::array<QString, 3> verbs{QStringLiteral("Clicked"), QStringLiteral("Double-clicked"),
                                              QStringLiteral("Triple-clicked")};
    finishAfterSettle(call, [what = verbs.at(static_cast<std::size_t>(count - 1)), t = *target, hit] {
        return QStringLiteral("%1 at %2 on %3").arg(what, pointText(t), hit);
    });
}

/// @brief The mouse_move tool.
void mouseMove(const ToolCall &call)
{
    const QJsonObject args = call.arguments();
    QString error;
    const auto target = resolveTarget(args, &error);
    if (!target) {
        call.fail(error);
        return;
    }
    mouse(target->window, QEvent::MouseMove, target->pos, Qt::NoButton,
          parseModifiers(args.value(QStringLiteral("modifiers"))));
    finishAfterSettle(call, [t = *target] {
        return QStringLiteral("Pointer at %1 over %2").arg(pointText(t), hitDescription(t.window, t.pos));
    });
}

/// @brief Resolves both ends of a drag; the end is looked up in the start's window.
/// @return Whether both ends are valid and in the same window (@p error set otherwise).
bool resolveDrag(const QJsonObject &args, Target *from, Target *to, QString *error)
{
    const auto start = resolveTarget(args, error);
    if (!start)
        return false;
    QJsonObject endArgs = args;
    endArgs.insert(QStringLiteral("window"), ObjectTree::idFor(start->window));
    const auto end = resolveTarget(endArgs, error,
                                   {QStringLiteral("toObject"), QStringLiteral("toX"), QStringLiteral("toY")});
    if (!end)
        return false;
    if (end->window != start->window) {
        *error = QStringLiteral("Start and end are in different windows");
        return false;
    }
    *from = *start;
    *to = *end;
    return true;
}

/// @brief The mouse_drag tool.
void mouseDrag(const ToolCall &call)
{
    const QJsonObject args = call.arguments();
    QString error;
    Target from;
    Target to;
    if (!resolveDrag(args, &from, &to, &error)) {
        call.fail(error);
        return;
    }
    const auto button = parseButton(args.value(QStringLiteral("button")));
    if (!button) {
        call.fail(QStringLiteral("Unknown button"));
        return;
    }
    const Qt::KeyboardModifiers mods = parseModifiers(args.value(QStringLiteral("modifiers")));
    const int steps = qBound(1, args.value(QStringLiteral("steps")).toInt(10), 200);

    const QPointer<QWindow> w = from.window;
    const int dblInterval = QGuiApplication::styleHints()->mouseDoubleClickInterval();
    mouse(w, QEvent::MouseMove, from.pos, Qt::NoButton, mods, dblInterval + 1);
    mouse(w, QEvent::MouseButtonPress, from.pos, *button, mods);
    for (int i = 1; i <= steps; ++i) {
        const QPointF p = from.pos + (to.pos - from.pos) * (static_cast<double>(i) / steps);
        mouse(w, QEvent::MouseMove, p, Qt::NoButton, mods, 16);
    }
    mouse(w, QEvent::MouseButtonRelease, to.pos, *button, mods);
    nextTimestamp(dblInterval + 1);

    finishAfterSettle(call, [a = from, b = to] {
        return QStringLiteral("Dragged from (%1, %2) to (%3, %4) in %5; now over %6")
            .arg(a.pos.x()).arg(a.pos.y()).arg(b.pos.x()).arg(b.pos.y())
            .arg(windowText(b.window), hitDescription(b.window, b.pos));
    });
}

/// @brief Reads a wheel delta argument (in notches) as an angle delta.
/// @return The angle, or std::nullopt if it exceeds kMaxScrollNotches (@p error set).
std::optional<int> wheelAngle(const QJsonObject &args, const QString &key, QString *error)
{
    const double notches = args.value(key).toDouble();
    if (!std::isfinite(notches) || std::abs(notches) > kMaxScrollNotches) {
        *error = QStringLiteral("'%1' must be between -%2 and %2 notches").arg(key).arg(kMaxScrollNotches);
        return std::nullopt;
    }
    return qRound(-notches * kAnglePerNotch);
}

/// @brief The mouse_scroll tool.
void mouseScroll(const ToolCall &call)
{
    const QJsonObject args = call.arguments();
    QString error;
    const auto target = resolveTarget(args, &error);
    const auto dx = wheelAngle(args, QStringLiteral("deltaX"), &error);
    const auto dy = wheelAngle(args, QStringLiteral("deltaY"), &error);
    if (!target || !dx || !dy) {
        call.fail(error);
        return;
    }
    const QPoint angle(*dx, *dy);
    if (angle.isNull()) {
        call.fail(QStringLiteral("Give a non-zero deltaX or deltaY"));
        return;
    }
    const Qt::KeyboardModifiers mods = parseModifiers(args.value(QStringLiteral("modifiers")));
    QWindow *w = target->window;
    mouse(w, QEvent::MouseMove, target->pos, Qt::NoButton, mods);
    QWheelEvent ev(target->pos, w->mapToGlobal(target->pos), QPoint(), angle, pointer().buttons, mods,
                   Qt::NoScrollPhase, false, Qt::MouseEventSynthesizedByApplication);
    ev.setTimestamp(static_cast<ulong>(nextTimestamp()));
    QCoreApplication::sendEvent(w, &ev);
    finishAfterSettle(call, [t = *target, angle] {
        return QStringLiteral("Scrolled (%1, %2) notches at %3 over %4")
            .arg(-angle.x() / static_cast<double>(kAnglePerNotch))
            .arg(-angle.y() / static_cast<double>(kAnglePerNotch))
            .arg(pointText(t), hitDescription(t.window, t.pos));
    });
}

// --- keyboard ------------------------------------------------------------------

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
    const bool printable = (key >= 0x21 && key < 0x7f) || (key >= 0xa0 && key < 0x01000000);
    if (!printable)
        return {};
    // Qt key codes for letters are upper case; the text follows Shift.
    const auto ucs = static_cast<char32_t>(key);
    const QString s = QString::fromUcs4(&ucs, 1);
    return (mods & Qt::ShiftModifier) ? s.toUpper() : s.toLower();
}

/// @brief Delivers one key event to @p w (if it still exists).
void sendKey(QWindow *w, QEvent::Type type, int key, Qt::KeyboardModifiers mods, const QString &text)
{
    if (w)
        qt_handleKeyEvent(w, type, key, mods, text, false, 1);
}

/// @brief Presses the modifiers, presses and releases the key, then releases the modifiers (as QTest does).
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

/// @brief The window that receives keys: the "object" argument's window (after
///        giving that object focus), or the "window" argument's.
/// @return The window, or nullptr with @p error set.
QWindow *keyboardTarget(const QJsonObject &args, QString *error)
{
    if (!args.contains(QStringLiteral("object")))
        return Gui::findWindow(args.value(QStringLiteral("window")).toString(), error);
    QObject *o = find(args.value(QStringLiteral("object")).toString(), error);
    if (!o)
        return nullptr;
    QWindow *w = nullptr;
    QRectF rect;
    if (!Gui::objectGeometry(o, &w, &rect) || !w) {
        *error = QStringLiteral("%1 is not shown in a window").arg(describe(o));
        return nullptr;
    }
    // QQuickItem::forceActiveFocus() or QWidget::setFocus(), found by name to avoid linking either module.
    const QMetaObject *mo = o->metaObject();
    if (mo->indexOfMethod("forceActiveFocus()") >= 0) {
        QMetaObject::invokeMethod(o, "forceActiveFocus");
    } else if (mo->indexOfMethod("setFocus()") >= 0) {
        QMetaObject::invokeMethod(o, "setFocus");
    }
    return w;
}

/// @brief Keyboard events only reach Qt Quick's focus item while its window is
///        active (Qt Widgets does not care), so the window is activated first
///        and the platform gets this long to do it.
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
    const auto elapsed = std::make_shared<QElapsedTimer>();
    elapsed->start();
    QObject::connect(poll, &QTimer::timeout, poll, [poll, window, elapsed, action] {
        if (window && !window->isActive() && !elapsed->hasExpired(kActivationTimeoutMs))
            return;
        poll->stop();
        action();
    });
    poll->start(5);
}

/// @brief Parses a QKeySequence in portable syntax, rejecting unknown key names.
std::optional<QKeySequence> parseKeys(const QString &keys)
{
    QKeySequence seq = QKeySequence::fromString(keys, QKeySequence::PortableText);
    if (seq.isEmpty())
        return std::nullopt;
    for (int i = 0; i < seq.count(); ++i) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access): QKeySequence has no at(); i < count()
        if (seq[i].key() == Qt::Key_unknown)
            return std::nullopt;
    }
    return seq;
}

/// @brief Presses every combination of @p seq, @p repeat times.
void pressSequence(const QPointer<QWindow> &w, const QKeySequence &seq, int repeat)
{
    for (int r = 0; r < repeat && w; ++r) {
        for (int i = 0; i < seq.count() && w; ++i) {
            // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access): QKeySequence has no at(); i < count()
            const QKeyCombination kc = seq[i];
            const int key = static_cast<int>(kc.key());
            keyClick(w, key, kc.keyboardModifiers(), textForKey(key, kc.keyboardModifiers()));
        }
    }
}

/// @brief The key_press tool.
void keyPress(const ToolCall &call)
{
    const QJsonObject args = call.arguments();
    const QString keys = args.value(QStringLiteral("keys")).toString();
    const auto seq = parseKeys(keys);
    if (!seq) {
        call.fail(QStringLiteral("Cannot parse key sequence '%1'").arg(keys));
        return;
    }
    QString error;
    const QPointer<QWindow> w = keyboardTarget(args, &error);
    if (!w) {
        call.fail(error);
        return;
    }
    const int repeat = qBound(1, args.value(QStringLiteral("repeat")).toInt(1), 100);
    whenActive(call, w, [call, w, seq = *seq, repeat] {
        pressSequence(w, seq, repeat);
        finishAfterSettle(call, [pressed = seq.toString(QKeySequence::PortableText), where = windowText(w), repeat] {
            const QString times = repeat > 1 ? QStringLiteral(" x%1").arg(repeat) : QString();
            return QStringLiteral("Pressed %1%2 in %3. %4").arg(pressed, times, where, focusSummary());
        });
    });
}

/// @brief The key code, modifiers and event text that type one character (@p chunk:
///        a code unit, or a surrogate pair).
struct TypedKey
{
    int key = Qt::Key_unknown;   ///< Qt key code.
    Qt::KeyboardModifiers mods;  ///< Shift for upper-case letters.
    QString text;                ///< Event text.
};

/// @brief How to type @p chunk (one character) as a key event.
TypedKey keyForCharacter(const QString &chunk)
{
    const QChar c = chunk.at(0);
    TypedKey k;
    k.text = chunk;
    if (c == QLatin1Char('\n') || c == QLatin1Char('\r')) {
        k.key = Qt::Key_Return;
        k.text = QStringLiteral("\r");
    } else if (c == QLatin1Char('\t')) {
        k.key = Qt::Key_Tab;
    } else if (c == QLatin1Char(' ')) {
        k.key = Qt::Key_Space;
    } else if (chunk.size() == 1) {
        k.key = c.toUpper().unicode();
        if (c.isLetter() && c.isUpper())
            k.mods = Qt::ShiftModifier;
    }
    return k;
}

/// @brief Sends @p text as key events and finishes the call after settling.
void typeText(const ToolCall &call, const QPointer<QWindow> &w, const QString &text)
{
    int typed = 0;
    for (qsizetype i = 0; i < text.size() && w; ++i) {
        QString chunk(text.at(i));
        if (text.at(i).isHighSurrogate() && i + 1 < text.size())
            chunk += text.at(++i);
        const TypedKey k = keyForCharacter(chunk);
        sendKey(w, QEvent::KeyPress, k.key, k.mods, k.text);
        sendKey(w, QEvent::KeyRelease, k.key, k.mods, k.text);
        ++typed;
    }
    finishAfterSettle(call, [typed, where = windowText(w)] {
        return QStringLiteral("Typed %1 character(s) in %2. %3").arg(typed).arg(where, focusSummary());
    });
}

/// @brief The type_text tool.
void typeTextTool(const ToolCall &call)
{
    const QJsonObject args = call.arguments();
    QString error;
    const QPointer<QWindow> w = keyboardTarget(args, &error);
    if (!w) {
        call.fail(error);
        return;
    }
    whenActive(call, w, [call, w, text = args.value(QStringLiteral("text")).toString()] { typeText(call, w, text); });
}

// --- registration ------------------------------------------------------------

/// @brief Registers an asynchronous tool from its parts.
void addTool(Server &server, const char *name, const char *title, const QString &description,
             const QJsonObject &schema, AsyncToolHandler handler)
{
    ToolDefinition def;
    def.name = QString::fromLatin1(name);
    def.title = QString::fromLatin1(title);
    def.description = description;
    def.inputSchema = schema;
    server.addAsyncTool(def, std::move(handler));
}

/// @brief Registers the four mouse tools.
void installMouseTools(Server &server)
{
    addTool(server, "mouse_click", "Click",
            QStringLiteral("Click (or double-click) at a window coordinate or on an object. Reports what was under the pointer."),
            pointerSchema({
                {QStringLiteral("button"), Schema::enumProperty({QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("middle"),
                                                                 QStringLiteral("back"), QStringLiteral("forward")},
                                                                QStringLiteral("Mouse button (default left)."))},
                {QStringLiteral("count"), Schema::property("integer", QStringLiteral("1 = click, 2 = double-click, 3 = triple-click (default 1)."))},
            }),
            mouseClick);
    addTool(server, "mouse_move", "Move pointer",
            QStringLiteral("Move the mouse pointer (hover) to a window coordinate or object. "
                           "Buttons pressed by earlier tools stay pressed."),
            pointerSchema({}), mouseMove);
    addTool(server, "mouse_drag", "Drag",
            QStringLiteral("Press at a start point, move to an end point in steps, and release. For sliders, "
                           "scrollbars, splitters, selections and item dragging within the application. Native "
                           "drag-and-drop (QDrag) is not supported. Both points must be in the same window."),
            pointerSchema({
                {QStringLiteral("toObject"), Schema::property("string", QStringLiteral("Object spec of the drop target (center)."))},
                {QStringLiteral("toX"), Schema::property("number", QStringLiteral("End X in window coordinates."))},
                {QStringLiteral("toY"), Schema::property("number", QStringLiteral("End Y in window coordinates."))},
                {QStringLiteral("button"), Schema::enumProperty({QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("middle")},
                                                                QStringLiteral("Mouse button (default left)."))},
                {QStringLiteral("steps"), Schema::property("integer", QStringLiteral("Intermediate move events (default 10)."))},
            }),
            mouseDrag);
    addTool(server, "mouse_scroll", "Scroll",
            QStringLiteral("Turn the mouse wheel over a window coordinate or object."),
            pointerSchema({
                {QStringLiteral("deltaY"), Schema::property("number", QStringLiteral("Wheel notches; positive scrolls down (default 0, at most 1000)."))},
                {QStringLiteral("deltaX"), Schema::property("number", QStringLiteral("Wheel notches; positive scrolls right (default 0, at most 1000)."))},
            }),
            mouseScroll);
}

/// @brief Registers key_press and type_text.
void installKeyboardTools(Server &server)
{
    addTool(server, "key_press", "Press keys",
            QStringLiteral("Press a key or key combination, in QKeySequence portable syntax: 'Return', 'Escape', 'Tab', "
                           "'Backspace', 'Delete', 'Up', 'PgDown', 'F5', 'Ctrl+S', 'Shift+Tab', 'Ctrl+Shift+Z', or a "
                           "comma-separated sequence like 'Ctrl+K, Ctrl+C'. 'Ctrl' means Qt's ControlModifier, which is "
                           "Command on macOS, so it matches the application's shortcuts. Shortcuts are honored. "
                           "Keys go to the focused object of the target window."),
            keyboardSchema(QStringLiteral("keys"), Schema::property("string", QStringLiteral("Key sequence.")),
                           {{QStringLiteral("repeat"), Schema::property("integer", QStringLiteral("Press the sequence this many times (default 1)."))}}),
            keyPress);
    addTool(server, "type_text", "Type text",
            QStringLiteral("Type text into the focused object as individual key events ('\\n' presses Return, "
                           "'\\t' Tab). Pass 'object' to focus a field first."),
            keyboardSchema(QStringLiteral("text"), Schema::property("string", QStringLiteral("Text to type."))),
            typeTextTool);
}

} // namespace

void installInputTools(Server &server)
{
    server.appendInstructions(QStringLiteral(
        "Input tools inject synthetic mouse and keyboard events into the application. After acting, "
        "check the result with screenshot, object_inspect or events_read rather than assuming it worked."));
    installMouseTools(server);
    installKeyboardTools(server);
}

} // namespace QtMcp
