/// @file arguments.cpp
/// @brief A command's options read as Python's argparse read them.

#include "arguments.h"

#include "common.h"

#include <QtCore/QJsonValue>

namespace Sonde::Cli {

namespace {

/// @brief How wide argparse makes its text: $COLUMNS (else 80), less 2.
qsizetype textWidth()
{
    bool ok = false;
    const int columns = qEnvironmentVariableIntValue("COLUMNS", &ok);
    return (ok && columns > 0 ? columns : 80) - 2;
}

/// @brief @p parts in lines of at most textWidth(), each line after the first starting with
///        @p indent; the first starts after @p prefix, which isn't included. As argparse's
///        usage formatter does it.
QStringList usageLines(const QStringList &parts, const QString &indent, const QString &prefix)
{
    QStringList lines;
    QStringList line;
    qsizetype length = prefix.isNull() ? indent.size() - 1 : prefix.size() - 1;
    for (const QString &part : parts) {
        if (length + 1 + part.size() > textWidth() && !line.isEmpty()) {
            lines.append(indent + line.join(u' '));
            line.clear();
            length = indent.size() - 1;
        }
        line.append(part);
        length += part.size() + 1;
    }
    if (!line.isEmpty())
        lines.append(indent + line.join(u' '));
    if (!prefix.isNull() && !lines.isEmpty())
        lines.first() = lines.first().mid(indent.size());
    return lines;
}

/// @brief The usage of @p spec, wrapped as argparse wraps it.
QString usage(const ArgumentSpec &spec)
{
    QStringList options{ QStringLiteral("[-h]") };
    for (const auto &flag : spec.flags)
        options.append(QStringLiteral("[%1]").arg(flag.first));
    for (const ValueOption &option : spec.values)
        options.append(QStringLiteral("[%1 %2]").arg(option.name, option.metavar));
    QStringList positionals;
    if (!spec.positional.isEmpty()) {
        positionals.append(spec.positionalOptional
                                   ? QStringLiteral("[%1]").arg(spec.positional)
                                   : QStringLiteral("[%1 ...]").arg(spec.positional));
    }
    const QString prefix = QStringLiteral("usage: ");
    QString line = prefix
            + QStringList{ spec.prog, options.join(u' '), positionals.join(u' ') }
                      .join(u' ')
                      .trimmed();
    if (line.size() <= textWidth())
        return line;
    const QString indent(prefix.size() + spec.prog.size() + 1, u' ');
    QStringList lines = usageLines(QStringList{ spec.prog } + options, indent, prefix);
    if (!positionals.isEmpty())
        lines += usageLines(positionals, indent, QString());
    return prefix + lines.join(u'\n');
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
    // argparse puts the help in a column after the longest name, but no further than 24.
    qsizetype longest = spec.positional.size();
    for (const auto &option : std::as_const(options))
        longest = qMax(longest, option.first.size());
    const qsizetype column = qMin<qsizetype>(longest + 4, 24);
    const auto entry = [column](const QString &name, const QString &help) {
        if (help.isEmpty())
            return QStringLiteral("  %1\n").arg(name);
        if (name.size() + 4 <= column)
            return QStringLiteral("  %1%2\n").arg(name.leftJustified(column - 2), help);
        return QStringLiteral("  %1\n%2%3\n").arg(name, QString(column, u' '), help);
    };
    QString out = usage(spec) + u'\n';
    if (!spec.positional.isEmpty()) {
        out += QStringLiteral("\npositional arguments:\n")
                + entry(spec.positional, spec.positionalHelp);
    }
    out += QStringLiteral("\noptions:\n");
    for (const auto &[name, help] : std::as_const(options))
        out += entry(name, help);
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
            const bool room = !spec.positionalOptional || out.positionals.isEmpty();
            if (!spec.positional.isEmpty() && room && (inRun || !positionalsTaken)) {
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
