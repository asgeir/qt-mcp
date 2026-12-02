/// @file types.cpp
/// @brief Implementation of the value types in types.h.

#include <sonde/types.h>

#include <QtCore/QJsonDocument>

#include <array>

namespace Sonde {

/// @brief Wire names of the log levels, indexed by LogLevel.
constexpr std::array<const char *, 8> kLevelNames{
    "debug", "info", "notice", "warning", "error", "critical", "alert", "emergency",
};

QString logLevelName(LogLevel level)
{
    return QString::fromLatin1(kLevelNames.at(static_cast<std::size_t>(level)));
}

std::optional<LogLevel> logLevelFromName(QStringView name)
{
    int level = 0;
    for (const char *candidate : kLevelNames) {
        if (name.compare(QLatin1StringView(candidate), Qt::CaseInsensitive) == 0)
            return static_cast<LogLevel>(level);
        ++level;
    }
    return std::nullopt;
}

QStringList logLevelNames()
{
    QStringList names;
    for (const char *n : kLevelNames)
        names << QString::fromLatin1(n);
    return names;
}

// ---------------------------------------------------------------------------

QJsonObject ToolDefinition::toJson() const
{
    QJsonObject o{ { QStringLiteral("name"), name } };
    if (!title.isEmpty())
        o.insert(QStringLiteral("title"), title);
    if (!description.isEmpty())
        o.insert(QStringLiteral("description"), description);
    QJsonObject schema = inputSchema;
    if (!schema.contains(QStringLiteral("type")))
        schema.insert(QStringLiteral("type"), QStringLiteral("object"));
    o.insert(QStringLiteral("inputSchema"), schema);
    if (!outputSchema.isEmpty())
        o.insert(QStringLiteral("outputSchema"), outputSchema);
    if (!annotations.isEmpty())
        o.insert(QStringLiteral("annotations"), annotations);
    return o;
}

/// @brief ToolResult's implicitly shared contents.
class ToolResultData : public QSharedData
{
public:
    QJsonArray content; ///< Content blocks in order.
    QJsonObject structured; ///< structuredContent, omitted when empty.
    bool isError = false; ///< Whether isError is reported.
};

ToolResult::ToolResult() : d(new ToolResultData) { }
ToolResult::ToolResult(const ToolResult &other) = default;
ToolResult &ToolResult::operator=(const ToolResult &other) = default;
ToolResult::~ToolResult() = default;

bool ToolResult::isError() const
{
    return d->isError;
}

QJsonArray ToolResult::content() const
{
    return d->content;
}

ToolResult ToolResult::text(const QString &text)
{
    return ToolResult().addText(text);
}

ToolResult ToolResult::error(const QString &message)
{
    return ToolResult().addText(message).setError(true);
}

ToolResult ToolResult::image(const QByteArray &data, const QString &mimeType)
{
    return ToolResult().addImage(data, mimeType);
}

ToolResult ToolResult::structured(const QJsonObject &object)
{
    return ToolResult()
            .addText(QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Indented)))
            .setStructuredContent(object);
}

ToolResult &ToolResult::addText(const QString &text)
{
    d->content.append(QJsonObject{ { QStringLiteral("type"), QStringLiteral("text") },
                                   { QStringLiteral("text"), text } });
    return *this;
}

ToolResult &ToolResult::addImage(const QByteArray &data, const QString &mimeType)
{
    d->content.append(QJsonObject{ { QStringLiteral("type"), QStringLiteral("image") },
                                   { QStringLiteral("data"), QString::fromLatin1(data.toBase64()) },
                                   { QStringLiteral("mimeType"), mimeType } });
    return *this;
}

ToolResult &ToolResult::addContent(const QJsonObject &contentBlock)
{
    d->content.append(contentBlock);
    return *this;
}

ToolResult &ToolResult::setStructuredContent(const QJsonObject &object)
{
    d->structured = object;
    return *this;
}

ToolResult &ToolResult::setError(bool isError)
{
    d->isError = isError;
    return *this;
}

QJsonObject ToolResult::toJson() const
{
    QJsonObject o{ { QStringLiteral("content"), d->content } };
    if (!d->structured.isEmpty())
        o.insert(QStringLiteral("structuredContent"), d->structured);
    if (d->isError)
        o.insert(QStringLiteral("isError"), true);
    return o;
}

// ---------------------------------------------------------------------------

QJsonObject ResourceDefinition::toJson() const
{
    QJsonObject o{ { QStringLiteral("uri"), uri },
                   { QStringLiteral("name"), name.isEmpty() ? uri : name } };
    if (!title.isEmpty())
        o.insert(QStringLiteral("title"), title);
    if (!description.isEmpty())
        o.insert(QStringLiteral("description"), description);
    if (!mimeType.isEmpty())
        o.insert(QStringLiteral("mimeType"), mimeType);
    return o;
}

ResourceContents ResourceContents::fromText(const QString &text, const QString &mimeType)
{
    ResourceContents c;
    c.text = text;
    c.mimeType = mimeType;
    return c;
}

ResourceContents ResourceContents::fromBlob(const QByteArray &data, const QString &mimeType)
{
    ResourceContents c;
    c.blob = data;
    c.mimeType = mimeType;
    c.isBinary = true;
    return c;
}

// ---------------------------------------------------------------------------

QJsonObject Event::toJson() const
{
    QJsonObject o{
        { QStringLiteral("sequence"), static_cast<qint64>(sequence) },
        { QStringLiteral("timestamp"), timestamp.toString(Qt::ISODateWithMs) },
        { QStringLiteral("source"), source },
        { QStringLiteral("level"), logLevelName(level) },
        { QStringLiteral("message"), message },
    };
    if (!category.isEmpty())
        o.insert(QStringLiteral("category"), category);
    if (!data.isEmpty())
        o.insert(QStringLiteral("data"), data);
    return o;
}

QString Event::toLine() const
{
    QString where = source;
    if (!category.isEmpty())
        where += QLatin1Char('[') + category + QLatin1Char(']');
    QString line = QStringLiteral("#%1 %2 %3 %4: %5")
                           .arg(sequence)
                           .arg(timestamp.toString(QStringLiteral("HH:mm:ss.zzz")),
                                logLevelName(level), where, message);
    if (!data.isEmpty()) {
        // Lists of objects, such as a stall's stack samples, are summarised: the message
        // says what they hold, and toJson() has them in full.
        QJsonObject shown = data;
        for (auto it = shown.begin(); it != shown.end(); ++it) {
            const QJsonArray list = it.value().toArray();
            if (it.value().isArray() && !list.isEmpty() && list.first().isObject())
                it.value() = QStringLiteral("(%1 items)").arg(list.size());
        }
        line += QLatin1Char(' ')
                + QString::fromUtf8(QJsonDocument(shown).toJson(QJsonDocument::Compact));
    }
    return line;
}

} // namespace Sonde
