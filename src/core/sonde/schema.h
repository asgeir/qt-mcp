#pragma once

/// @file schema.h
/// @brief Helpers for writing the JSON Schemas of tool arguments.
///
/// Tool schemas are plain QJsonObjects; these functions only make the common
/// shapes shorter to write and consistent:
/// @code
/// def.inputSchema = Schema::object({
///     {"name",  Schema::property(JsonType::String, "Who to greet.")},
///     {"times", Schema::property(JsonType::Integer, "How often (default 1).")},
///     {"style", Schema::enumProperty({"plain", "loud"}, "Greeting style (default plain).")},
/// }, {"name"});
/// @endcode

#include <sonde/global.h>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QStringList>

namespace Sonde {

/// @brief The JSON Schema types a property may have.
enum class JsonType {
    String, ///< "string"
    Integer, ///< "integer"
    Number, ///< "number"
    Boolean, ///< "boolean"
    Array, ///< "array"
    Object, ///< "object"
};

/// @brief The JSON Schema name of @p type, such as "string".
inline QString jsonTypeName(JsonType type)
{
    switch (type) {
    case JsonType::String:
        return QStringLiteral("string");
    case JsonType::Integer:
        return QStringLiteral("integer");
    case JsonType::Number:
        return QStringLiteral("number");
    case JsonType::Boolean:
        return QStringLiteral("boolean");
    case JsonType::Array:
        return QStringLiteral("array");
    case JsonType::Object:
        return QStringLiteral("object");
    }
    Q_UNREACHABLE_RETURN(QString());
}

} // namespace Sonde

/// @brief Builders for tool argument schemas (JSON Schema subsets that the
///        server's argument check understands: type, enum, required).
namespace Sonde::Schema {

/// @brief @p schema with "description" set to @p description, unless that is empty: a
///        description that says nothing (an array's items, say) costs tokens in every session.
inline QJsonObject described(QJsonObject schema, const QString &description)
{
    if (!description.isEmpty())
        schema.insert(QStringLiteral("description"), description);
    return schema;
}

/// @brief A property of a JSON @p type. An empty @p description is left out, as in the
///        builders below.
inline QJsonObject property(JsonType type, const QString &description)
{
    return described({ { QStringLiteral("type"), jsonTypeName(type) } }, description);
}

/// @brief A property of any JSON type.
inline QJsonObject anyProperty(const QString &description)
{
    return described({ }, description);
}

/// @brief A string property restricted to @p values.
inline QJsonObject enumProperty(const QStringList &values, const QString &description)
{
    return described({ { QStringLiteral("type"), QStringLiteral("string") },
                       { QStringLiteral("enum"), QJsonArray::fromStringList(values) } },
                     description);
}

/// @brief An array property whose elements match @p items (an empty object allows anything).
inline QJsonObject arrayProperty(const QJsonObject &items, const QString &description)
{
    QJsonObject p = described({ { QStringLiteral("type"), QStringLiteral("array") } }, description);
    if (!items.isEmpty())
        p.insert(QStringLiteral("items"), items);
    return p;
}

/// @brief The schema of a tool's arguments: an object with @p properties, of which @p required must be given.
///
/// Arguments not listed in @p properties are refused by the server (see the
/// user guide), so list every argument the tool accepts.
inline QJsonObject object(const QJsonObject &properties, const QStringList &required = { })
{
    QJsonObject s{ { QStringLiteral("type"), QStringLiteral("object") },
                   { QStringLiteral("properties"), properties } };
    if (!required.isEmpty())
        s.insert(QStringLiteral("required"), QJsonArray::fromStringList(required));
    return s;
}

} // namespace Sonde::Schema
