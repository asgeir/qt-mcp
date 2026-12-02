/// @file bridgecommand.cpp
/// @brief `sonde bridge`: an MCP client's stdio connection to this checkout's application, or
///        to one in a container (`--docker`).

#include "bridgecommand.h"

#include "arguments.h"
#include "bridge.h"
#include "common.h"
#include "endpoints.h"
#include "project.h"
#include "replaceprocess.h"

#include <QtCore/QDir>
#include <QtCore/QProcess>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtCore/QThread>

#include <cstdio>
#include <cstdlib>
#include <optional>

namespace Sonde::Cli {

namespace {

/// @brief The IDs of the running containers that pass docker ps filter @p filter (all of
///        them if it is empty).
QStringList dockerPs(const QString &filter)
{
    QStringList args{ QStringLiteral("ps"), QStringLiteral("-q") };
    if (!filter.isEmpty())
        args << QStringLiteral("--filter") << filter;
    QProcess docker;
    docker.start(QStringLiteral("docker"), args);
    docker.waitForFinished(-1);
    return QString::fromLocal8Bit(docker.readAllStandardOutput())
            .split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
}

/// @brief Whether a local socket @p socket exists in container @p id, where the application
///        would create it: as given if it is a path, else in the container's temporary
///        directory, as QLocalServer does.
bool hasSocket(const QString &id, const QString &socket)
{
    QProcess docker;
    docker.start(QStringLiteral("docker"),
                 { QStringLiteral("exec"), id, QStringLiteral("sh"), QStringLiteral("-c"),
                   QStringLiteral("case \"$1\" in /*) p=\"$1\" ;; *) p=\"${TMPDIR:-/tmp}/$1\" ;; "
                                  "esac; test -S \"$p\""),
                   QStringLiteral("sh"), socket });
    docker.waitForFinished(-1);
    return docker.exitStatus() == QProcess::NormalExit && docker.exitCode() == 0;
}

/// @brief The running containers that @p target names: "auto" (those where @p socket
///        exists), a docker ps filter (anything with '=', such as label=KEY=VALUE or
///        ancestor=IMAGE), or a name or an id.
QStringList findContainers(const QString &target, const QString &socket)
{
    if (target == QLatin1StringView("auto")) {
        QStringList found;
        for (const QString &id : dockerPs({ })) {
            if (hasSocket(id, socket))
                found << id;
        }
        return found;
    }
    if (target.contains(u'='))
        return dockerPs(target);
    if (QStringList byName = dockerPs(QStringLiteral("name=^/%1$").arg(target)); !byName.isEmpty())
        return byName;
    return dockerPs(QStringLiteral("id=") + target).isEmpty() ? QStringList()
                                                              : QStringList{ target };
}

/// @brief Becomes `docker exec -i <container> sonde-bridge --wait <socket>` for the running
///        container that @p target matches, waiting for one (up to @p timeout seconds, or for
///        ever if 0). @p user, if not empty, is the user to run it as. With "auto", several
///        containers with the socket is an error: which one is meant can't be told.
[[noreturn]] void dockerBridge(const QString &target, const QString &socket, const QString &user,
                               int timeout)
{
    if (QStandardPaths::findExecutable(QStringLiteral("docker")).isEmpty())
        fail(QStringLiteral("docker is not on PATH"), 1);
    const QString what = target == QLatin1StringView("auto")
            ? QStringLiteral("with the socket '%1'").arg(socket)
            : QStringLiteral("matching '%1'").arg(target);
    int waited = 0;
    bool announced = false;
    QStringList found;
    while ((found = findContainers(target, socket)).isEmpty()) {
        if (timeout != 0 && waited >= timeout)
            fail(QStringLiteral("no running container %1").arg(what), 1);
        if (!announced) {
            printError(QStringLiteral("sonde: waiting for a running container %1").arg(what));
            announced = true;
        }
        QThread::sleep(1);
        ++waited;
    }
    if (target == QLatin1StringView("auto") && found.size() > 1) {
        fail(QStringLiteral("%1 running containers have the socket '%2' (%3); name one, or "
                            "give a filter such as ancestor=IMAGE or label=KEY=VALUE")
                     .arg(found.size())
                     .arg(socket, found.join(QStringLiteral(", "))),
             1);
    }
    printError(QStringLiteral("sonde: using container %1").arg(found.first()));
    QStringList args{ QStringLiteral("exec"), QStringLiteral("-i") };
    if (!user.isEmpty())
        args << QStringLiteral("--user") << user;
    args << found.first() << QStringLiteral("sonde-bridge") << QStringLiteral("--wait") << socket;
    replaceProcess(QStringLiteral("docker"), args);
}

/// @brief What `sonde bridge` accepts, as the Python `sonde`'s argparse had it.
ArgumentSpec bridgeArguments()
{
    return { QStringLiteral("sonde bridge"),
             { },
             QStringLiteral("socket"),
             { { QStringLiteral("--hold"), QStringLiteral("HOLD"),
                 QStringLiteral("passed on to sonde-bridge --hold"), false },
               { QStringLiteral("--docker"), QStringLiteral("CONTAINER"), QString(), false },
               { QStringLiteral("--user"), QStringLiteral("USER"),
                 QStringLiteral("with --docker: the user the application runs as"), false },
               { QStringLiteral("--timeout"), QStringLiteral("TIMEOUT"),
                 QStringLiteral("with --docker: seconds to wait"), true } },
             true,
             QStringLiteral("with --docker: the socket name") };
}

/// @brief Runs the bridge on this checkout's socket, @p local, holding requests @p hold
///        seconds (empty: the default) while the application is away: the program in
///        "bridge", if set, otherwise in this process.
[[noreturn]] void runBridge(const QJsonObject &config, const Project &project, const QString &local,
                            const QString &hold)
{
    const QJsonValue program = config.value(QStringLiteral("bridge"));
    if (program.isString() && !program.toString().isEmpty()) {
        QStringList args{ QStringLiteral("--reconnect") };
        if (!hold.isEmpty())
            args << QStringLiteral("--hold") << hold;
        replaceProcess(QDir(project.root).filePath(program.toString()), args << local);
    }
    Bridge::RetryPolicy policy;
    policy.retry = true;
    policy.reconnect = true;
    if (!hold.isEmpty()) {
        const std::optional<int> seconds = Bridge::holdSeconds(hold);
        if (!seconds) {
            printError(
                    QStringLiteral("sonde-bridge: --hold needs a number of seconds (0 to 3600)"));
            exitWith(2);
        }
        policy.holdSeconds = *seconds;
    }
    const int status = Bridge::run(local, policy);
    static_cast<void>(std::fflush(stdout));
    std::_Exit(status); // the thread reading stdin may still be blocked
}

} // namespace

void bridgeCommand(const Options &options, const QStringList &rest)
{
    const Arguments arguments = parseArguments(bridgeArguments(), rest);
    const QString docker = arguments.values.value(QStringLiteral("--docker"));
    if (!docker.isEmpty()) {
        QString socket = arguments.positionals.value(0);
        if (socket.isEmpty()) {
            const Project project = findProject(options.config);
            const Endpoints ends(loadConfig(project), project.root);
            if (ends.local().isEmpty())
                fail(QStringLiteral("give the socket name, or set \"local\" in the configuration"));
            socket = ends.local();
        }
        dockerBridge(docker, socket, arguments.values.value(QStringLiteral("--user")),
                     arguments.values.value(QStringLiteral("--timeout"), QStringLiteral("0"))
                             .trimmed()
                             .toInt());
    }
    const Project project = findProject(options.config);
    const QJsonObject config = loadConfig(project);
    Endpoints ends(config, project.root);
    if (ends.local().isEmpty()) {
        fail(QStringLiteral(
                "`sonde bridge` needs \"local\": the bridge talks to the local socket"));
    }
    if (ends.portRange())
        ends.learnPort(); // if a copy is running, endpoint.json gets its port
    project.makeState();
    ends.write(project.endpointFile());
    runBridge(config, project, ends.local(), arguments.values.value(QStringLiteral("--hold")));
}

} // namespace Sonde::Cli
