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

/// @brief The first running container that @p target names (a name, an id, or
///        label=KEY=VALUE), or nothing.
std::optional<QString> findContainer(const QString &target)
{
    const auto ps = [](const QString &filter) {
        QProcess docker;
        docker.start(
                QStringLiteral("docker"),
                { QStringLiteral("ps"), QStringLiteral("-q"), QStringLiteral("--filter"), filter });
        docker.waitForFinished(-1);
        return QString::fromLocal8Bit(docker.readAllStandardOutput());
    };
    QString ids;
    if (target.startsWith(QLatin1StringView("label="))) {
        ids = ps(target);
    } else {
        ids = ps(QStringLiteral("name=^/%1$").arg(target));
        if (ids.trimmed().isEmpty()) {
            const QString byId = ps(QStringLiteral("id=") + target);
            ids = byId.trimmed().isEmpty() ? QString() : target;
        }
    }
    const QStringList found =
            ids.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (found.isEmpty())
        return std::nullopt;
    return found.first();
}

/// @brief Becomes `docker exec -i <container> sonde-bridge --wait <socket>` for the running
///        container that @p target matches, waiting for one (up to @p timeout seconds, or for
///        ever if 0). @p user, if not empty, is the user to run it as.
[[noreturn]] void dockerBridge(const QString &target, const QString &socket, const QString &user,
                               int timeout)
{
    if (QStandardPaths::findExecutable(QStringLiteral("docker")).isEmpty())
        fail(QStringLiteral("docker is not on PATH"), 1);
    int waited = 0;
    bool announced = false;
    std::optional<QString> container;
    while (!(container = findContainer(target))) {
        if (timeout != 0 && waited >= timeout)
            fail(QStringLiteral("no running container matches '%1'").arg(target), 1);
        if (!announced) {
            printError(QStringLiteral("sonde: waiting for a running container matching '%1'")
                               .arg(target));
            announced = true;
        }
        QThread::sleep(1);
        ++waited;
    }
    printError(QStringLiteral("sonde: using container %1").arg(*container));
    QStringList args{ QStringLiteral("exec"), QStringLiteral("-i") };
    if (!user.isEmpty())
        args << QStringLiteral("--user") << user;
    args << *container << QStringLiteral("sonde-bridge") << QStringLiteral("--wait") << socket;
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
