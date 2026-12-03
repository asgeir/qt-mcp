/// @file statetools.cpp
/// @brief state_wait, state_snapshot and state_diff: waiting for and comparing application state.

#include "server_p.h"

#include <sonde/introspectiontools.h>
#include <sonde/objecttree.h>
#include <sonde/schema.h>

#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QMap>
#include <QtCore/QMetaProperty>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QTimer>

#include <algorithm>
#include <array>
#include <memory>

namespace Sonde {

using namespace ObjectTree;

namespace {

/// @brief How often state_wait checks its condition.
constexpr int kPollMs = 50;
/// @brief Default and longest state_wait timeout.
constexpr int kDefaultTimeoutMs = 5000;
constexpr int kMaxTimeoutMs = 60000; ///< See kDefaultTimeoutMs.
/// @brief Most snapshots kept; the oldest goes when another is taken.
constexpr qsizetype kMaxSnapshots = 5;
/// @brief Default and largest number of objects in a snapshot.
constexpr int kDefaultSnapshotObjects = 2000;
constexpr int kMaxSnapshotObjects = 10000; ///< See kDefaultSnapshotObjects.
/// @brief Longest property value kept in a snapshot, as JSON text.
constexpr qsizetype kMaxValueText = 200;
/// @brief Default and largest number of changes state_diff lists.
constexpr int kDefaultChanges = 200;
constexpr int kMaxChanges = 2000; ///< See kDefaultChanges.

// --- state_wait --------------------------------------------------------------

/// @brief What state_wait waits for.
struct Condition
{
    /// @brief A property value, an object appearing, or an object going.
    enum class Kind { Property, Exists, Gone };
    Kind kind = Kind::Property; ///< Which kind of condition.
    QString spec; ///< The object (to read, or to find).
    QByteArray property; ///< Property to read (Kind::Property).
    QString test; ///< "equals", "notEquals", "contains" or "" (true-ish).
    QJsonValue expected; ///< The value the test compares with.
};

/// @brief Whether @p v counts as true: true, non-zero, or a non-empty string, array or object.
bool truthy(const QJsonValue &v)
{
    switch (v.type()) {
    case QJsonValue::Bool:
        return v.toBool();
    case QJsonValue::Double:
        return v.toDouble() != 0;
    case QJsonValue::String:
        return !v.toString().isEmpty();
    case QJsonValue::Array:
        return !v.toArray().isEmpty();
    case QJsonValue::Object:
        return !v.toObject().isEmpty();
    default:
        return false;
    }
}

/// @brief Whether @p value passes @p c's test.
bool passes(const Condition &c, const QJsonValue &value)
{
    if (c.test == QLatin1StringView("equals"))
        return value == c.expected;
    if (c.test == QLatin1StringView("notEquals"))
        return value != c.expected;
    if (c.test == QLatin1StringView("contains")) {
        if (value.isArray())
            return value.toArray().contains(c.expected);
        return value.toVariant().toString().contains(c.expected.toVariant().toString());
    }
    return truthy(value);
}

/// @brief Parses state_wait's arguments. @return The condition, or std::nullopt with @p error set.
std::optional<Condition> parseCondition(const QJsonObject &args, QString *error)
{
    Condition c;
    const int given = static_cast<int>(args.contains(QStringLiteral("property")))
            + static_cast<int>(args.contains(QStringLiteral("exists")))
            + static_cast<int>(args.contains(QStringLiteral("gone")));
    if (given != 1) {
        *error = QStringLiteral(
                "Give exactly one of: object + property (with equals, notEquals or contains, or "
                "none "
                "to wait until it is true), exists (an object spec), or gone (an object spec)");
        return std::nullopt;
    }
    if (args.contains(QStringLiteral("exists")) || args.contains(QStringLiteral("gone"))) {
        const bool exists = args.contains(QStringLiteral("exists"));
        c.kind = exists ? Condition::Kind::Exists : Condition::Kind::Gone;
        c.spec = args.value(exists ? QStringLiteral("exists") : QStringLiteral("gone")).toString();
        return c;
    }
    c.spec = args.value(QStringLiteral("object")).toString();
    c.property = args.value(QStringLiteral("property")).toString().toLatin1();
    if (c.spec.isEmpty()) {
        *error = QStringLiteral("'property' needs 'object'");
        return std::nullopt;
    }
    for (const char *test : { "equals", "notEquals", "contains" }) {
        if (args.contains(QLatin1StringView(test))) {
            if (!c.test.isEmpty()) {
                *error = QStringLiteral("Give at most one of equals, notEquals and contains");
                return std::nullopt;
            }
            c.test = QString::fromLatin1(test);
            c.expected = args.value(QLatin1StringView(test));
        }
    }
    return c;
}

/// @brief One check of @p c. @return Whether it holds; @p state describes what was seen,
///        and @p error is set if the condition can never hold (an object without the property).
bool check(const Condition &c, QString *state, QJsonValue *value, QString *error)
{
    const QObject *o = find(c.spec).value_or(nullptr);
    if (c.kind == Condition::Kind::Exists) {
        *state = o ? describe(o) : QStringLiteral("not found yet");
        return o != nullptr;
    }
    if (c.kind == Condition::Kind::Gone) {
        *state = o ? describe(o) + QStringLiteral(" still exists") : QStringLiteral("gone");
        return o == nullptr;
    }
    if (!o) {
        *state = QStringLiteral("%1 not found yet").arg(c.spec);
        return false;
    }
    if (o->metaObject()->indexOfProperty(c.property.constData()) < 0
        && !o->dynamicPropertyNames().contains(c.property)) {
        *error = QStringLiteral("%1 has no property '%2'")
                         .arg(describe(o), QString::fromLatin1(c.property));
        return false;
    }
    *value = variantToJson(o->property(c.property.constData()));
    *state = QStringLiteral("%1 %2 = %3")
                     .arg(describeBrief(o), QString::fromLatin1(c.property), jsonText(*value));
    return passes(c, *value);
}

/// @brief The state_wait tool.
void waitUntil(const ToolCall &call)
{
    QString error;
    const auto condition = parseCondition(call.arguments(), &error);
    if (!condition) {
        call.fail(error);
        return;
    }
    const int timeout =
            qBound(0, call.arguments().value(QStringLiteral("timeoutMs")).toInt(kDefaultTimeoutMs),
                   kMaxTimeoutMs);
    const auto elapsed = std::make_shared<QElapsedTimer>();
    elapsed->start();

    // Returns true once the call is finished.
    const auto attempt = [call, condition, timeout, elapsed]() -> bool {
        QString state;
        QString fatal;
        QJsonValue value;
        const bool met = check(*condition, &state, &value, &fatal);
        if (!fatal.isEmpty()) {
            call.fail(fatal);
            return true;
        }
        const qint64 waited = elapsed->elapsed();
        if (!met && waited < timeout)
            return false;
        QJsonObject result{ { QStringLiteral("met"), met },
                            { QStringLiteral("waitedMs"), waited },
                            { QStringLiteral("state"), state } };
        if (condition->kind == Condition::Kind::Property)
            result.insert(QStringLiteral("value"), value);
        call.finish(ToolResult::structured(result).setMessage(
                met ? QStringLiteral("Condition met after %1 ms.").arg(waited)
                    : QStringLiteral("Timed out after %1 ms.").arg(waited)));
        return true;
    };
    if (attempt())
        return;
    auto *timer = new QTimer(call.context());
    QObject::connect(timer, &QTimer::timeout, timer, [timer, attempt] {
        if (attempt())
            timer->stop();
    });
    timer->start(kPollMs);
}

// --- state_snapshot / state_diff -----------------------------------------------

/// @brief One object in a snapshot.
struct ObjectState
{
    QString description; ///< describeBrief() when the snapshot was taken.
    QByteArray
            className; ///< Class, so a new object at a freed address isn't taken for the old one.
    QMap<QString, QString> values; ///< Property name -> compact JSON text.
};

/// @brief A snapshot: objects by id, in tree order.
struct Snapshot
{
    QString name; ///< "s1", "s2", ...
    QString root; ///< The "root" spec it started from (empty: the whole tree).
    int maxObjects = kDefaultSnapshotObjects; ///< The object limit it was taken with.
    QHash<QString, ObjectState> objects; ///< By idFor().
    QStringList order; ///< Ids in tree order.
    bool truncated = false; ///< Whether the object limit was reached.
};

/// @brief Whether @p p changes just because time passes, so a diff would always report it.
bool changesWithTime(const QMetaProperty &p)
{
    // (declaring class, property): QTimer::remainingTime counts down while the timer runs.
    static const std::array<std::pair<QLatin1StringView, QLatin1StringView>, 1> kClock{ {
            { QLatin1StringView("QTimer"), QLatin1StringView("remainingTime") },
    } };
    const QLatin1StringView cls(p.enclosingMetaObject()->className());
    const QLatin1StringView name(p.name());
    return std::any_of(kClock.begin(), kClock.end(),
                       [&](const auto &c) { return c.first == cls && c.second == name; });
}

/// @brief The readable properties of @p o, as compact JSON text, leaving out those that
/// change with time alone.
QMap<QString, QString> propertyValues(const QObject *o)
{
    QMap<QString, QString> values;
    const QMetaObject *mo = o->metaObject();
    for (int i = 0; i < mo->propertyCount(); ++i) {
        const QMetaProperty p = mo->property(i);
        if (!p.isReadable() || changesWithTime(p))
            continue;
        QString text = jsonText(variantToJson(p.read(o)));
        if (text.size() > kMaxValueText)
            text = text.left(kMaxValueText - 3) + QStringLiteral("...");
        values.insert(QString::fromLatin1(p.name()), text);
    }
    return values;
}

/// @brief Takes a snapshot of the objects under @p start (breadth-first, hidden ones included).
Snapshot takeSnapshot(const QObjectList &start, int maxObjects)
{
    Snapshot s;
    QSet<const QObject *> seen;
    QObjectList queue = start;
    for (qsizetype i = 0; i < queue.size(); ++i) {
        QObject *o = queue.at(i);
        if (seen.contains(o))
            continue;
        if (s.order.size() >= maxObjects) {
            s.truncated = true;
            break;
        }
        seen.insert(o);
        const QString id = idFor(o);
        s.order << id;
        s.objects.insert(id, { describeBrief(o), o->metaObject()->className(), propertyValues(o) });
        queue << children(o);
    }
    return s;
}

/// @brief The snapshots, oldest first, shared by the two tools.
struct Snapshots
{
    QList<Snapshot> list; ///< At most kMaxSnapshots.
    int next = 1; ///< Number of the next snapshot.

    /// @brief The snapshot called @p name, or nullptr.
    const Snapshot *byName(const QString &name) const
    {
        for (const Snapshot &s : list) {
            if (s.name == name)
                return &s;
        }
        return nullptr;
    }

    /// @brief The names of the snapshots kept, for error messages.
    QString names() const
    {
        QStringList n;
        for (const Snapshot &s : list)
            n << s.name;
        return n.isEmpty() ? QStringLiteral("none") : n.join(QStringLiteral(", "));
    }
};

/// @brief The objects a snapshot starts from: the object @p root names, or the roots of the tree.
std::optional<QObjectList> snapshotStart(const QString &root, QString *error)
{
    if (root.isEmpty())
        return roots();
    const auto o = find(root);
    if (!o) {
        *error = o.error().message;
        return std::nullopt;
    }
    return QObjectList{ *o };
}

/// @brief The state_snapshot tool.
ToolResult stateSnapshot(Snapshots *snapshots, const QJsonObject &args)
{
    QString error;
    const QString root = args.value(QStringLiteral("root")).toString();
    const auto start = snapshotStart(root, &error);
    if (!start)
        return ToolResult::error(error);
    const int maxObjects =
            qBound(1, args.value(QStringLiteral("maxObjects")).toInt(kDefaultSnapshotObjects),
                   kMaxSnapshotObjects);
    Snapshot s = takeSnapshot(*start, maxObjects);
    const QString name = QStringLiteral("s%1").arg(snapshots->next++);
    s.name = name;
    s.root = root;
    s.maxObjects = maxObjects;
    qsizetype values = 0;
    for (const ObjectState &o : std::as_const(s.objects))
        values += o.values.size();
    QString text =
            QStringLiteral("Compare with state_diff {\"from\": \"%1\"} after acting.").arg(name);
    if (s.truncated)
        text += QStringLiteral(" Stopped at %1 objects; use 'root' to narrow it.").arg(maxObjects);
    const QJsonObject result{ { QStringLiteral("snapshot"), name },
                              { QStringLiteral("objects"), s.order.size() },
                              { QStringLiteral("values"), values },
                              { QStringLiteral("truncated"), s.truncated } };
    snapshots->list << std::move(s);
    if (snapshots->list.size() > kMaxSnapshots)
        snapshots->list.removeFirst();
    return ToolResult::structured(result).setMessage(text);
}

/// @brief Appends the changes of one object to @p lines, skipping @p ignore. @return How many.
int objectChanges(const ObjectState &before, const ObjectState &after, const QSet<QString> &ignore,
                  QStringList *lines)
{
    int n = 0;
    for (auto it = after.values.cbegin(); it != after.values.cend(); ++it) {
        if (ignore.contains(it.key()))
            continue;
        const QString old = before.values.value(it.key());
        if (old == it.value())
            continue;
        *lines << QStringLiteral("~ %1: %2 %3 -> %4")
                          .arg(after.description, it.key(), old, it.value());
        ++n;
    }
    return n;
}

/// @brief The "+", "-" and "~" lines from @p from to @p to. @return How many changes.
int diffLines(const Snapshot &from, const Snapshot &to, const QSet<QString> &ignore,
              QStringList *lines)
{
    int changes = 0;
    for (const QString &id : to.order) {
        const ObjectState &after = to.objects.value(id);
        const auto before = from.objects.constFind(id);
        if (before == from.objects.cend() || before->className != after.className) {
            *lines << QStringLiteral("+ %1 (new)").arg(after.description);
            ++changes;
        } else {
            changes += objectChanges(*before, after, ignore, lines);
        }
    }
    for (const QString &id : from.order) {
        const auto after = to.objects.constFind(id);
        if (after == to.objects.cend() || after->className != from.objects.value(id).className) {
            *lines << QStringLiteral("- %1 (gone)").arg(from.objects.value(id).description);
            ++changes;
        }
    }
    return changes;
}

/// @brief The snapshot named by the argument @p key, with an error listing the kept ones if there is none.
const Snapshot *namedSnapshot(const Snapshots *snapshots, const QJsonObject &args,
                              const QString &key, QString *error)
{
    const QString name = args.value(key).toString();
    const Snapshot *s = snapshots->byName(name);
    if (!s) {
        *error = QStringLiteral("No snapshot '%1'. Snapshots kept: %2")
                         .arg(name, snapshots->names());
    }
    return s;
}

/// @brief The state_diff tool.
ToolResult stateDiff(const Snapshots *snapshots, const QJsonObject &args)
{
    QString error;
    const Snapshot *from = namedSnapshot(snapshots, args, QStringLiteral("from"), &error);
    if (!from)
        return ToolResult::error(error);
    Snapshot now;
    const Snapshot *to = &now;
    if (args.contains(QStringLiteral("to"))) {
        to = namedSnapshot(snapshots, args, QStringLiteral("to"), &error);
        if (!to)
            return ToolResult::error(error);
    } else {
        // Now, from the same place the snapshot started.
        const auto start = snapshotStart(from->root, &error);
        if (!start)
            return ToolResult::error(QStringLiteral("The snapshot's root is gone: %1").arg(error));
        // With the same limit, or every object past the snapshot's limit would look new.
        now = takeSnapshot(*start, from->maxObjects);
    }
    QSet<QString> ignore;
    for (const auto &v : args.value(QStringLiteral("ignore")).toArray())
        ignore.insert(v.toString());
    const int maxChanges =
            qBound(1, args.value(QStringLiteral("maxChanges")).toInt(kDefaultChanges), kMaxChanges);

    QStringList lines;
    const int changes = diffLines(*from, *to, ignore, &lines);
    const QString toName = to == &now ? QStringLiteral("now") : to->name;
    QString text = changes == 0
            ? QStringLiteral("No changes from %1 to %2.").arg(from->name, toName)
            : QStringLiteral("%1 change(s) from %2 to %3.").arg(changes).arg(from->name, toName);
    if (lines.size() > maxChanges) {
        text += QStringLiteral(" %1 more not listed (raise maxChanges, or 'ignore' noisy "
                               "properties).")
                        .arg(lines.size() - maxChanges);
    }
    if (from->truncated || to->truncated) {
        text += QStringLiteral(" Snapshots stop at %1 objects, so objects near that limit may "
                               "show as new or gone only because the tree grew or shrank; "
                               "narrow it with 'root'.")
                        .arg(from->maxObjects);
    }
    return ToolResult::structured({ { QStringLiteral("changes"), changes },
                                    { QStringLiteral("changeList"),
                                      QJsonArray::fromStringList(lines.mid(0, maxChanges)) } })
            .setMessage(text);
}

/// @brief Registers app_status, which runs on the sessions' thread.
void installAppStatus(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("app_status");
    def.title = QStringLiteral("Is the application responding?");
    def.description = QStringLiteral(
            "Whether the main thread is responding; if not, how long it has been blocked, how "
            "many tool calls wait for it, and the last few blocks that ended. With "
            "SONDE_THREADED=1 it answers even while the main thread is blocked: use it when "
            "other tools time out with \"has not responded\".");
    def.inputSchema = Schema::object({ });
    def.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    ServerPrivate *d = ServerPrivate::get(&server);
    d->addThreadSafeTool(def, [d](const ToolCall &call) { call.finish(d->appStatus()); });
}

/// @brief Registers app_stall_arm, which runs on the sessions' thread (design 0016).
void installStallArm(Server &server)
{
    static constexpr int kDefaultThresholdMs = 100;
    static constexpr int kDefaultIntervalMs = 100;
    static constexpr int kDefaultMaxSamples = 50;
    static constexpr int kMaxSamples = 100;
    static constexpr int kMaxForMs = 60000;
    ToolDefinition def;
    def.name = QStringLiteral("app_stall_arm");
    def.title = QStringLiteral("Sample the next stall closely");
    def.description = QStringLiteral(
            "Before an action expected to freeze the main thread: sample its stack often, and "
            "from shorter stalls, during the next stall. Then act and event_wait on source "
            "'stalls'.");
    def.inputSchema = Schema::object({
            { QStringLiteral("thresholdMs"),
              Schema::property(
                      JsonType::Integer,
                      QStringLiteral("From this long (default %1).").arg(kDefaultThresholdMs)) },
            { QStringLiteral("intervalMs"),
              Schema::property(
                      JsonType::Integer,
                      QStringLiteral("Between samples (default %1).").arg(kDefaultIntervalMs)) },
            { QStringLiteral("maxSamples"),
              Schema::property(JsonType::Integer,
                               QStringLiteral("Default %1, at most %2.")
                                       .arg(kDefaultMaxSamples)
                                       .arg(kMaxSamples)) },
            { QStringLiteral("forMs"),
              Schema::property(
                      JsonType::Integer,
                      QStringLiteral("Give up after (default, at most %1).").arg(kMaxForMs)) },
    });
    ServerPrivate *d = ServerPrivate::get(&server);
    d->addThreadSafeTool(def, [d](const ToolCall &call) {
        const QJsonObject args = call.arguments();
        const auto [samplers, why] = d->stackSamplers();
        if (samplers.empty()) {
            call.fail(QStringLiteral("Stack samples are off: %1.").arg(why));
            return;
        }
        Detail::StackSampler::Settings settings;
        settings.threshold = std::chrono::milliseconds(
                qBound(10, args.value(QStringLiteral("thresholdMs")).toInt(kDefaultThresholdMs),
                       kMaxForMs));
        settings.interval = std::chrono::milliseconds(qBound(
                10, args.value(QStringLiteral("intervalMs")).toInt(kDefaultIntervalMs), kMaxForMs));
        settings.maxSamples = qBound(
                1, args.value(QStringLiteral("maxSamples")).toInt(kDefaultMaxSamples), kMaxSamples);
        const int forMs =
                qBound(1, args.value(QStringLiteral("forMs")).toInt(kMaxForMs), kMaxForMs);
        for (const auto &sampler : samplers)
            sampler->arm(settings, std::chrono::milliseconds(forMs));
        call.finish(ToolResult::text(
                QStringLiteral("Armed: the next stall of %1 ms or more in the next %2 s is "
                               "sampled every %3 ms, up to %4 samples. Act now, then event_wait "
                               "on source 'stalls'.")
                        .arg(settings.threshold.count())
                        .arg(static_cast<double>(forMs) / 1000.0, 0, 'f', 1)
                        .arg(settings.interval.count())
                        .arg(settings.maxSamples)));
    });
}

/// @brief Registers state_wait.
void installWaitUntil(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("state_wait");
    def.title = QStringLiteral("Wait for a condition");
    def.description = QStringLiteral(
            "Wait until a condition holds, instead of sleeping: a property has a value (object and "
            "property, with equals, notEquals or contains; with none of them, until it is true, "
            "non-zero or non-empty), an object exists (exists), or none is left (gone). Objects "
            "are looked up again each time. A timeout isn't an error: the reply says met=false and "
            "what it saw last.");
    def.inputSchema = Schema::object({
            { QStringLiteral("object"),
              Schema::property(JsonType::String,
                               QStringLiteral("Object spec whose property to watch.")) },
            { QStringLiteral("property"),
              Schema::property(JsonType::String,
                               QStringLiteral("Property name, e.g. 'enabled' or 'text'.")) },
            { QStringLiteral("equals"),
              Schema::anyProperty(QStringLiteral("Until the property equals this plain JSON value "
                                                 "(\"\", not \"\\\"\\\"\").")) },
            { QStringLiteral("notEquals"),
              Schema::anyProperty(QStringLiteral("Until the property differs from this value.")) },
            { QStringLiteral("contains"),
              Schema::anyProperty(
                      QStringLiteral("Until the property (text or list) contains this.")) },
            { QStringLiteral("exists"),
              Schema::property(JsonType::String,
                               QStringLiteral("Until an object matches this spec.")) },
            { QStringLiteral("gone"),
              Schema::property(JsonType::String,
                               QStringLiteral("Until no object matches this spec.")) },
            { QStringLiteral("timeoutMs"),
              Schema::property(JsonType::Integer,
                               QStringLiteral("Longest wait (default %1, at most %2).")
                                       .arg(kDefaultTimeoutMs)
                                       .arg(kMaxTimeoutMs)) },
    });
    def.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    server.addAsyncTool(def, waitUntil);
}

/// @brief Registers state_snapshot and state_diff.
void installSnapshots(Server &server)
{
    const auto snapshots = std::make_shared<Snapshots>();

    ToolDefinition snap;
    snap.name = QStringLiteral("state_snapshot");
    snap.title = QStringLiteral("Snapshot the state");
    snap.description = QStringLiteral("Record every object in the tree (or under 'root') and its "
                                      "readable properties, so state_diff can show "
                                      "what an action changed. Hidden objects are included. "
                                      "Snapshots are kept on the server (the %1 most "
                                      "recent), named s1, s2, ...")
                               .arg(kMaxSnapshots);
    snap.inputSchema = Schema::object({
            { QStringLiteral("root"),
              Schema::property(
                      JsonType::String,
                      QStringLiteral("Object spec to start from (default: the whole tree).")) },
            { QStringLiteral("maxObjects"),
              Schema::property(JsonType::Integer,
                               QStringLiteral("Most objects to record (default %1, at most %2).")
                                       .arg(kDefaultSnapshotObjects)
                                       .arg(kMaxSnapshotObjects)) },
    });
    snap.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    server.addTool(snap, [snapshots](const QJsonObject &args) {
        return stateSnapshot(snapshots.get(), args);
    });

    ToolDefinition diff;
    diff.name = QStringLiteral("state_diff");
    diff.title = QStringLiteral("Compare states");
    diff.description = QStringLiteral("Show what changed between a snapshot and now (or another "
                                      "snapshot): objects created (+), destroyed (-), "
                                      "and properties whose value changed (~ object: property old "
                                      "-> new). 'ignore' leaves out noisy properties.");
    diff.inputSchema = Schema::object(
            {
                    { QStringLiteral("from"),
                      Schema::property(JsonType::String,
                                       QStringLiteral("Snapshot name, e.g. 's1'.")) },
                    { QStringLiteral("to"),
                      Schema::property(
                              JsonType::String,
                              QStringLiteral("Later snapshot to compare with (default: now).")) },
                    { QStringLiteral("ignore"),
                      Schema::arrayProperty(
                              Schema::property(JsonType::String, QString()),
                              QStringLiteral("Property names to leave out, e.g. ['geometry'].")) },
                    { QStringLiteral("maxChanges"),
                      Schema::property(
                              JsonType::Integer,
                              QStringLiteral("Most changes to list (default %1, at most %2).")
                                      .arg(kDefaultChanges)
                                      .arg(kMaxChanges)) },
            },
            { QStringLiteral("from") });
    diff.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    server.addTool(diff, [snapshots](const QJsonObject &args) {
        return stateDiff(snapshots.get(), args);
    });
}

} // namespace

void installStateTools(Server &server)
{
    if (server.hasTool(QStringLiteral("state_wait")))
        return;
    server.appendInstructions(
            QStringLiteral("To wait for the application, use state_wait (a property value, an "
                           "object appearing or going) or "
                           "event_wait (a log line or signal) rather than sleeping. To see what "
                           "an action changed, take a "
                           "state_snapshot before it and call state_diff after it."));
    installWaitUntil(server);
    installSnapshots(server);
    installAppStatus(server);
    installStallArm(server);
}

} // namespace Sonde
