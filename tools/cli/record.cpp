/// @file record.cpp
/// @brief `sonde record`: a person's input, recorded as a repro script (design 0035, phase 2).
///
/// The application records (`sonde/recordStart`, `sonde/recordStop`, in Sonde::Gui) and
/// returns the steps as JSON; this file writes them as the script `sonde run` runs.

#include "record.h"

#include "arguments.h"
#include "commands.h"
#include "common.h"
#include "project.h"
#include "run.h"

#include <QtCore/QDate>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QRegularExpression>
#include <QtCore/QTextStream>
#include <QtCore/QThread>

#include <atomic>
#include <cstdio>
#include <memory>
#include <thread>

namespace Sonde::Cli {

namespace {

/// @brief How long a recorded wait for an object waits, in ms.
constexpr int kWaitMs = 10000;
/// @brief How often `sonde record` fetches the recording so far, in ms.
constexpr int kPollMs = 1000;
/// @brief In how many slices it waits between fetches, to notice Enter quickly.
constexpr int kPollSteps = 10;

/// @brief @p value as JavaScript: an object's keys unquoted where they can be.
QString js(const QJsonValue &value)
{
    if (value.isObject()) {
        static const QRegularExpression identifier(QStringLiteral("^[A-Za-z_$][A-Za-z0-9_$]*$"));
        const QJsonObject o = value.toObject();
        if (o.isEmpty())
            return QStringLiteral("{}");
        QStringList parts;
        // "object" first, as people write it.
        QStringList keys = o.keys();
        if (keys.removeOne(QStringLiteral("object")))
            keys.prepend(QStringLiteral("object"));
        for (const QString &k : std::as_const(keys)) {
            const QString key = identifier.match(k).hasMatch()
                    ? k
                    : QString::fromUtf8(
                              QJsonDocument(QJsonArray{ k }).toJson(QJsonDocument::Compact))
                              .mid(1)
                              .chopped(1);
            parts << key + QStringLiteral(": ") + js(o.value(k));
        }
        return QStringLiteral("{ %1 }").arg(parts.join(QStringLiteral(", ")));
    }
    if (value.isArray()) {
        QStringList parts;
        for (const auto &v : value.toArray())
            parts << js(v);
        return QStringLiteral("[%1]").arg(parts.join(QStringLiteral(", ")));
    }
    // A string, number, boolean or null: JSON is JavaScript.
    return QString::fromUtf8(QJsonDocument(QJsonArray{ value }).toJson(QJsonDocument::Compact))
            .mid(1)
            .chopped(1);
}

/// @brief The line for one step.
QString stepLine(const QJsonObject &step)
{
    const QString call = step.value(QStringLiteral("call")).toString();
    QJsonObject args = step.value(QStringLiteral("args")).toObject();
    if (call == QLatin1StringView("cell_click")) {
        // A cell has no object to name: find it, then click there.
        QJsonObject click{ { QStringLiteral("window"), QStringLiteral("@@cell.window") },
                           { QStringLiteral("x"), QStringLiteral("@@cell.centerX") },
                           { QStringLiteral("y"), QStringLiteral("@@cell.centerY") } };
        if (args.contains(QStringLiteral("count")))
            click.insert(QStringLiteral("count"), args.take(QStringLiteral("count")));
        QString line = QStringLiteral("{ const cell = model_locate(%1); input_click(%2); }")
                               .arg(js(args), js(click));
        return line.replace(QRegularExpression(QStringLiteral("\"@@([a-zA-Z.]+)\"")),
                            QStringLiteral("\\1"));
    }
    if (step.contains(QStringLiteral("secret"))) {
        const int index = step.value(QStringLiteral("secret")).toInt();
        const QString object = args.value(QStringLiteral("object")).toString();
        args.insert(QStringLiteral("text"), QStringLiteral("@@args"));
        QString line = QStringLiteral("%1(%2);").arg(call, js(args));
        return line.replace(
                QStringLiteral("\"@@args\""),
                QStringLiteral("args[%1] /* the password for %2 */").arg(index).arg(object));
    }
    return QStringLiteral("%1(%2);").arg(call, js(args));
}

} // namespace

QString recordedScript(const QJsonObject &recording, const QString &date, bool restarted)
{
    QStringList out;
    out << QStringLiteral("// Recorded by `sonde record` on %1.").arg(date);
    const QJsonArray secrets = recording.value(QStringLiteral("secrets")).toArray();
    if (!secrets.isEmpty()) {
        QStringList names;
        for (qsizetype i = 0; i < secrets.size(); ++i)
            names << QStringLiteral("PASSWORD%1").arg(i + 1);
        out << QStringLiteral("// Run it with the password%1 typed while recording, in this order: "
                              "sonde run SCRIPT %2")
                        .arg(secrets.size() > 1 ? QStringLiteral("s") : QString(),
                             names.join(u' '));
    }
    if (restarted)
        out << QStringLiteral("start();");
    for (const auto &s : recording.value(QStringLiteral("steps")).toArray()) {
        const QJsonObject step = s.toObject();
        if (step.contains(QStringLiteral("pauseMs"))) {
            const qint64 ms = step.value(QStringLiteral("pauseMs")).toInteger();
            out << QStringLiteral("// sleep(%1);  // paused %2 s here while recording")
                            .arg(ms)
                            .arg(static_cast<double>(ms) / 1000.0, 0, 'f', 1);
        }
        if (step.contains(QStringLiteral("note")))
            out << QStringLiteral("// ") + step.value(QStringLiteral("note")).toString();
        if (step.contains(QStringLiteral("waitFor"))) {
            out << QStringLiteral("state_wait(%1);")
                            .arg(js(QJsonObject{ { QStringLiteral("exists"),
                                                   step.value(QStringLiteral("waitFor")) },
                                                 { QStringLiteral("timeoutMs"), kWaitMs } }));
        }
        out << stepLine(step);
    }
    out << QString();
    const QJsonArray logged = recording.value(QStringLiteral("loggedAfterLastStep")).toArray();
    if (logged.isEmpty()) {
        out << QStringLiteral(
                "// TODO: check what should be true now, for example with check(event_wait(...)) "
                "or check(state_wait(...)).");
    } else {
        out << QStringLiteral(
                "// TODO: check what should be true now. The application logged, after "
                "the last step:");
        for (qsizetype i = 0; i < logged.size() && i < 3; ++i) {
            out << QStringLiteral("// check(event_wait(%1));")
                            .arg(js(QJsonObject{ { QStringLiteral("contains"), logged.at(i) },
                                                 { QStringLiteral("sinceSequence"), 0 },
                                                 { QStringLiteral("timeoutMs"), 2000 } }));
        }
    }
    return out.join(u'\n') + u'\n';
}

void recordCommand(const Options &options, const QStringList &args)
{
    const ArgumentSpec &spec = command(QStringLiteral("record"))->spec;
    const Arguments parsed = parseArguments(spec, args);
    if (parsed.positionals.isEmpty())
        usageError(spec, QStringLiteral("the script to write is required"));
    const QString fileName = parsed.positionals.first();
    const bool restart = !parsed.flags.contains(QStringLiteral("--no-restart"));
    if (restart) {
        const Project project = findProject(options.config);
        start(loadConfig(project), project, true);
    }
    Client client = clientFrom(options);
    client.request(QStringLiteral("sonde/recordStart"), { });
    print(QStringLiteral("Recording. Use the application, and press Enter here when you're done. "
                         "Closing the application ends the recording too."));
    // At once, even into a pipe: a script driving `sonde record` waits for this line.
    static_cast<void>(std::fflush(stdout));

    // The recording is the application's: fetch it every second, so it outlives the
    // application, closed or crashed, while a thread waits for Enter.
    const auto entered = std::make_shared<std::atomic<bool>>(false);
    std::thread([entered] {
        QTextStream(stdin).readLine();
        *entered = true;
    }).detach();
    QJsonObject recording;
    bool closed = false;
    while (!closed && !*entered) {
        for (int i = 0; i < kPollSteps && !*entered; ++i)
            QThread::msleep(kPollMs / kPollSteps);
        if (*entered)
            break;
        try {
            recording = client.request(QStringLiteral("sonde/recordSteps"), { });
        } catch (const Exit &) {
            closed = true; // the application has gone: keep what it last gave
        }
    }
    if (!closed) {
        try {
            recording = client.request(QStringLiteral("sonde/recordStop"), { });
        } catch (const Exit &) {
            closed = true;
        }
    }
    if (closed) {
        print(QStringLiteral("The application closed: writing what was recorded until a moment "
                             "before."));
    }

    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        fail(QStringLiteral("cannot write %1: %2").arg(fileName, file.errorString()), 1);
    file.write(recordedScript(recording, QDate::currentDate().toString(Qt::ISODate), restart)
                       .toUtf8());
    file.close();

    const qsizetype steps = recording.value(QStringLiteral("steps")).toArray().size();
    print(QStringLiteral("wrote %1: %2 step%3; add a check where it says TODO")
                  .arg(fileName)
                  .arg(steps)
                  .arg(steps == 1 ? QString() : QStringLiteral("s")));
    const qsizetype secrets = recording.value(QStringLiteral("secrets")).toArray().size();
    if (secrets) {
        print(QStringLiteral("Passwords weren't written: run it with %1 argument%2, as its first "
                             "line says.")
                      .arg(secrets)
                      .arg(secrets == 1 ? QString() : QStringLiteral("s")));
    }
    print(QStringLiteral("It holds everything else you typed: read it before you share it."));
}

} // namespace Sonde::Cli
