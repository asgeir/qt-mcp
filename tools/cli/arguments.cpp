/// @file arguments.cpp
/// @brief A command's options read as Python's argparse read them.

#include "arguments.h"

#include "common.h"

#include <QtCore/QJsonValue>

namespace Sonde::Cli {

namespace {

/// @brief The usage line of @p spec.
QString usage(const ArgumentSpec &spec)
{
    QString out = QStringLiteral("usage: %1 [-h]").arg(spec.prog);
    for (const auto &flag : spec.flags)
        out += QStringLiteral(" [%1]").arg(flag.first);
    for (const ValueOption &option : spec.values)
        out += QStringLiteral(" [%1 %2]").arg(option.name, option.metavar);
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
    for (const ValueOption &option : spec.values)
        names.append(option.name);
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

/// @brief The option of @p spec named @p name that takes a value, or nothing.
const ValueOption *valueOption(const ArgumentSpec &spec, const QString &name)
{
    for (const ValueOption &option : spec.values) {
        if (option.name == name)
            return &option;
    }
    return nullptr;
}

/// @brief Whether @p arg looks like a negative number, which argparse takes as a value.
bool isNegativeNumber(const QString &arg)
{
    bool ok = false;
    arg.toDouble(&ok);
    return ok && arg.startsWith(u'-');
}

/// @brief The option of @p spec with its value attached to @p arg ("-n5"), or nothing.
const ValueOption *attachedShortOption(const ArgumentSpec &spec, const QString &arg)
{
    if (arg.startsWith(QLatin1StringView("--")) || arg.size() <= 2)
        return nullptr;
    return valueOption(spec, arg.left(2));
}

/// @brief @p value checked as @p option's: an integer, if it must be one.
QString checkedValue(const ArgumentSpec &spec, const ValueOption &option, const QString &value)
{
    if (option.integer) {
        bool ok = false;
        value.trimmed().toLongLong(&ok);
        if (!ok) {
            usageError(spec,
                       QStringLiteral("argument %1: invalid int value: %2")
                               .arg(option.name, pyRepr(QJsonValue(value))));
        }
    }
    return value;
}

/// @brief Reads the option at @p i in @p args into @p out, and its value, which may be the
///        next argument (then @p i moves to it). Prints the help and exits for `-h`.
/// @return Whether @p spec has the option.
bool takeOption(const ArgumentSpec &spec, const QStringList &args, qsizetype &i, Arguments &out)
{
    const QString &arg = args.at(i);
    if (const ValueOption *attached = attachedShortOption(spec, arg);
        attached && !arg.contains(u'=')) {
        out.values.insert(attached->name, checkedValue(spec, *attached, arg.mid(2)));
        return true;
    }
    const QString name = arg.section(u'=', 0, 0);
    const QString flag = matchFlag(spec, name);
    if (flag.isEmpty() && name != QLatin1StringView("-h"))
        return false;
    if (const ValueOption *option = valueOption(spec, flag)) {
        QString value;
        if (arg.contains(u'=')) {
            value = arg.section(u'=', 1);
        } else if (i + 1 < args.size()
                   && (!args.at(i + 1).startsWith(u'-') || isNegativeNumber(args.at(i + 1)))) {
            value = args.at(++i);
        } else {
            usageError(spec, QStringLiteral("argument %1: expected one argument").arg(flag));
        }
        out.values.insert(flag, checkedValue(spec, *option, value));
        return true;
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
    return true;
}

} // namespace

QString helpText(const ArgumentSpec &spec)
{
    QList<std::pair<QString, QString>> options{
        { QStringLiteral("-h, --help"), QStringLiteral("show this help message and exit") }
    };
    options += spec.flags;
    for (const ValueOption &option : spec.values) {
        options.append({ QStringLiteral("%1 %2").arg(option.name, option.metavar), option.help });
    }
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
    for (qsizetype i = 0; i < args.size(); ++i) {
        const QString &arg = args.at(i);
        if (!onlyPositionals && arg == QLatin1StringView("--")) {
            onlyPositionals = true;
            continue;
        }
        if (onlyPositionals || !arg.startsWith(u'-') || arg.size() == 1 || isNegativeNumber(arg)) {
            if (!spec.positional.isEmpty() && (inRun || !positionalsTaken)) {
                inRun = true;
                positionalsTaken = true;
                out.positionals.append(arg);
            } else {
                unrecognized.append(arg);
            }
            continue;
        }
        inRun = false;
        if (!takeOption(spec, args, i, out))
            unrecognized.append(arg);
    }
    if (!unrecognized.isEmpty()) {
        usageError(spec, QStringLiteral("unrecognized arguments: %1").arg(unrecognized.join(u' ')));
    }
    return out;
}

} // namespace Sonde::Cli
