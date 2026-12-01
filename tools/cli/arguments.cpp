/// @file arguments.cpp
/// @brief A command's options read as Python's argparse read them.

#include "arguments.h"

#include "common.h"

namespace Sonde::Cli {

namespace {

/// @brief The usage line of @p spec.
QString usage(const ArgumentSpec &spec)
{
    QString out = QStringLiteral("usage: %1 [-h]").arg(spec.prog);
    for (const auto &flag : spec.flags)
        out += QStringLiteral(" [%1]").arg(flag.first);
    if (!spec.positional.isEmpty())
        out += QStringLiteral(" [%1 ...]").arg(spec.positional);
    return out;
}

/// @brief Prints the usage and @p message, and exits with 2, as argparse's error() does.
[[noreturn]] void usageError(const ArgumentSpec &spec, const QString &message)
{
    printError(usage(spec));
    printError(QStringLiteral("%1: error: %2").arg(spec.prog, message));
    exitWith(2);
}

/// @brief The flag of @p spec that @p arg names, in full or abbreviated, or an empty string
///        for none. Fails if it is ambiguous.
QString matchFlag(const ArgumentSpec &spec, const QString &arg)
{
    QStringList names{ QStringLiteral("--help") };
    for (const auto &flag : spec.flags)
        names.append(flag.first);
    if (names.contains(arg))
        return arg;
    QStringList matches;
    if (arg.startsWith(QLatin1StringView("--"))) {
        for (const QString &name : std::as_const(names)) {
            if (name.startsWith(arg))
                matches.append(name);
        }
    }
    if (matches.size() > 1) {
        usageError(spec,
                   QStringLiteral("ambiguous option: %1 could match %2")
                           .arg(arg, matches.join(QStringLiteral(", "))));
    }
    return matches.isEmpty() ? QString() : matches.first();
}

} // namespace

QString helpText(const ArgumentSpec &spec)
{
    QList<std::pair<QString, QString>> options{
        { QStringLiteral("-h, --help"), QStringLiteral("show this help message and exit") }
    };
    options += spec.flags;
    qsizetype width = 0;
    for (const auto &option : std::as_const(options))
        width = qMax(width, option.first.size());
    QString out = usage(spec) + u'\n';
    if (!spec.positional.isEmpty())
        out += QStringLiteral("\npositional arguments:\n  %1\n").arg(spec.positional);
    out += QStringLiteral("\noptions:\n");
    for (const auto &[name, help] : std::as_const(options)) {
        out += help.isEmpty() ? QStringLiteral("  %1\n").arg(name)
                              : QStringLiteral("  %1  %2\n").arg(name.leftJustified(width), help);
    }
    return out;
}

Arguments parseArguments(const ArgumentSpec &spec, const QStringList &args)
{
    Arguments out;
    QStringList unrecognized;
    bool positionalsTaken = false; // argparse takes one run of them
    bool inRun = false;
    bool onlyPositionals = false;
    for (const QString &arg : args) {
        if (!onlyPositionals && arg == QLatin1StringView("--")) {
            onlyPositionals = true;
            continue;
        }
        if (!onlyPositionals && arg.startsWith(u'-') && arg.size() > 1) {
            inRun = false;
            const QString name = arg.section(u'=', 0, 0);
            const QString flag = matchFlag(spec, name);
            if (flag.isEmpty() && name != QLatin1StringView("-h")) {
                unrecognized.append(arg);
                continue;
            }
            if (arg.contains(u'=')) {
                usageError(spec,
                           QStringLiteral("argument %1: ignored explicit argument '%2'")
                                   .arg(flag.isEmpty() ? QStringLiteral("-h/--help") : flag,
                                        arg.section(u'=', 1)));
            }
            if (flag.isEmpty() || flag == QLatin1StringView("--help")) {
                write(helpText(spec));
                exitWith(0);
            }
            out.flags.insert(flag);
            continue;
        }
        if (!spec.positional.isEmpty() && (inRun || !positionalsTaken)) {
            inRun = true;
            positionalsTaken = true;
            out.positionals.append(arg);
        } else {
            unrecognized.append(arg);
        }
    }
    if (!unrecognized.isEmpty()) {
        usageError(spec, QStringLiteral("unrecognized arguments: %1").arg(unrecognized.join(u' ')));
    }
    return out;
}

} // namespace Sonde::Cli
