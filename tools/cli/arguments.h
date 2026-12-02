#pragma once

/// @file arguments.h
/// @brief A command's options read as Python's argparse read them in the Python `sonde`:
///        flags (abbreviated if unambiguous), `-h`, `--`, and the same messages.

#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <utility>

namespace Sonde::Cli {

/// @brief An option that takes a value, such as `-n N`.
struct ValueOption
{
    QString name; ///< The option: "-n" or "--timeout".
    QString metavar; ///< What usage calls its value: "N".
    QString help; ///< Its help text, or empty.
    bool integer = false; ///< Whether the value must be an integer.
};

/// @brief What a command accepts.
struct ArgumentSpec
{
    QString prog; ///< The command, as usage names it: "sonde trust".
    QList<std::pair<QString, QString>> flags; ///< Each flag ("--all") and its help text.
    QString positional; ///< The name of its positional arguments ("names"), or empty for none.
    QList<ValueOption> values; ///< The options with a value, listed after the flags.
    bool positionalOptional = false; ///< Whether it takes at most one positional argument
    ///< (argparse's nargs="?") instead of any number.
    QString positionalHelp; ///< The positional arguments' help text, or empty.
};

/// @brief The arguments read.
struct Arguments
{
    QSet<QString> flags; ///< The flags given, in full ("--revoke").
    QStringList positionals; ///< The positional arguments.
    QHash<QString, QString> values; ///< The value of each option given that takes one.
};

/// @brief Prints the usage of @p spec and @p message, and exits with 2, as argparse's error()
///        does.
[[noreturn]] void usageError(const ArgumentSpec &spec, const QString &message);

/// @brief Reads @p args as @p spec says. With `-h` or `--help`, prints the help and exits
///        with 0; with an argument it doesn't know, prints the usage and an error and exits
///        with 2.
Arguments parseArguments(const ArgumentSpec &spec, const QStringList &args);

/// @brief The help `-h` prints for @p spec.
QString helpText(const ArgumentSpec &spec);

} // namespace Sonde::Cli
