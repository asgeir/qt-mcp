#pragma once

/// @file describe.h
/// @brief How `sonde tools` and `sonde describe` show a tool: its first sentence, or its
///        description and arguments wrapped as Python's textwrap wraps them.

#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

namespace Sonde::Cli {

/// @brief The first sentence of a tool's description @p text, with its white space made
///        single spaces.
QString firstSentence(const QString &text);

/// @brief @p text in lines of at most @p width characters, as Python's textwrap.wrap()
///        makes them: the first line starts with @p initialIndent, the others with
///        @p subsequentIndent, and words that don't fit are broken (after a hyphen if they
///        have one).
QStringList wrap(const QString &text, int width, const QString &initialIndent,
                 const QString &subsequentIndent);

/// @brief A tool's name, title, description and arguments, as `sonde describe` shows them.
QString describeTool(const QJsonObject &tool);

} // namespace Sonde::Cli
