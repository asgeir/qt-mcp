/// @file main.cpp
/// @brief `sonde`: drive a Qt application with Sonde in it, for an AI agent (designs 0028
///        and 0030). The options before the command, and which command runs.

#include "arguments.h"
#include "client.h"
#include "common.h"
#include "endpoints.h"
#include "help.h"
#include "migrate.h"
#include "project.h"
#include "trustcommand.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QProcess>
#include <QtCore/QStandardPaths>

#include <cstdio>

using namespace Sonde::Cli;

namespace {

/// @brief Takes the options before the command off the front of @p args.
Options takeOptions(QStringList &args)
{
    Options options;
    while (!args.isEmpty()) {
        const QString option = args.first();
        if (option != QLatin1StringView("--config") && option != QLatin1StringView("--url")
            && option != QLatin1StringView("--token") && option != QLatin1StringView("--image")) {
            break;
        }
        if (args.size() < 2)
            fail(QStringLiteral("%1 needs a value").arg(option));
        const QString value = args.at(1);
        args.remove(0, 2);
        if (option == QLatin1StringView("--config")) {
            options.config = value;
        } else if (option == QLatin1StringView("--url")) {
            options.url = value;
        } else if (option == QLatin1StringView("--token")) {
            options.token = value;
        } else {
            options.image = value;
        }
    }
    return options;
}

/// @brief Runs `sonde-<command>` from PATH with @p rest, as git does, and returns its exit
///        status. Fails if there is none.
int runExternal(const QString &command, const QStringList &rest)
{
    const QString program = QStandardPaths::findExecutable(QStringLiteral("sonde-") + command);
    if (program.isEmpty())
        fail(QStringLiteral("no command '%1' (see sonde --help)").arg(command));
    QProcess process;
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    process.setInputChannelMode(QProcess::ForwardedInputChannel);
    process.start(program, rest);
    if (!process.waitForStarted(-1))
        fail(QStringLiteral("cannot start %1: %2").arg(program, process.errorString()), 1);
    process.waitForFinished(-1);
    return process.exitStatus() == QProcess::NormalExit ? process.exitCode() : 1;
}

/// @brief Whether @p command is one of the commands that start, stop or watch the
///        application, or the bridge, which aren't ported yet.
bool isUnported(const QString &command)
{
    static const QStringList commands{ QStringLiteral("start"), QStringLiteral("restart"),
                                       QStringLiteral("stop"),  QStringLiteral("status"),
                                       QStringLiteral("log"),   QStringLiteral("bridge") };
    return commands.contains(command);
}

/// @brief Runs the command in @p args (the arguments after the program's name).
int run(QStringList args)
{
    const Options options = takeOptions(args);
    if (args.isEmpty() || args.first() == QLatin1StringView("-h")
        || args.first() == QLatin1StringView("--help")
        || args.first() == QLatin1StringView("help")) {
        print(usageText());
        return 0;
    }
    if (args.first() == QLatin1StringView("--version")) {
        print(QStringLiteral("sonde %1 (Sonde for Qt)").arg(QStringLiteral(SONDE_VERSION_STRING)));
        return 0;
    }
    const QString command = args.first();
    const QStringList rest = args.mid(1);
    static const QStringList toolCommands{ QStringLiteral("tools"), QStringLiteral("describe"),
                                           QStringLiteral("call"), QStringLiteral("session") };
    if (toolCommands.contains(command)) {
        toolsCommand(options, command, rest);
    } else if (command.contains(u'_')) {
        toolsCommand(options, QStringLiteral("call"),
                     args); // sonde TOOL: tool names have an underscore
    } else if (command == QLatin1StringView("trust")) {
        trustCommand(parseTrustArguments(rest));
    } else if (command == QLatin1StringView("migrate")) {
        migrate(options.config);
    } else if (command == QLatin1StringView("endpoint")) {
        parseArguments({ QStringLiteral("sonde endpoint"), { }, { } }, rest);
        const Project project = findProject(options.config);
        showEndpoint(loadConfig(project), project);
    } else if (isUnported(command)) {
        fail(QStringLiteral("`%1` is not ported to C++ yet; use tools/sonde").arg(command));
    } else {
        return runExternal(command, rest);
    }
    return 0;
}

} // namespace

/// @brief The entry point: runs the command, and turns an Exit into its message and status.
int main(int argc, char **argv)
{
    const QCoreApplication app(argc, argv);
    try {
        return run(QCoreApplication::arguments().mid(1));
    } catch (const Exit &exit) {
        if (!exit.message.isEmpty())
            printError(QStringLiteral("sonde: ") + exit.message);
        static_cast<void>(std::fflush(stdout));
        return exit.status;
    }
}
