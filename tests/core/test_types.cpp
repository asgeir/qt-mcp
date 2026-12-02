#include <sonde/schema.h>
#include <sonde/types.h>

#include <QtCore/QJsonDocument>

#include <gtest/gtest.h>

using namespace Sonde;

TEST(LogLevel, NamesRoundTrip)
{
    const QStringList names = logLevelNames();
    ASSERT_EQ(names.size(), 8);
    for (int i = 0; i < names.size(); ++i) {
        EXPECT_EQ(logLevelName(LogLevel(i)), names.at(i));
        EXPECT_EQ(logLevelFromName(names.at(i)), LogLevel(i));
    }
    EXPECT_EQ(logLevelFromName(u"WARNING"), LogLevel::Warning);
    EXPECT_FALSE(logLevelFromName(u"loud").has_value());
}

TEST(ToolDefinition, ToJsonDefaultsSchemaType)
{
    ToolDefinition def;
    def.name = QStringLiteral("t");
    const QJsonObject j = def.toJson();
    EXPECT_EQ(j.value(QStringLiteral("name")).toString(), QStringLiteral("t"));
    EXPECT_EQ(j.value(QStringLiteral("inputSchema"))
                      .toObject()
                      .value(QStringLiteral("type"))
                      .toString(),
              QStringLiteral("object"));
    EXPECT_FALSE(j.contains(QStringLiteral("title")));
    EXPECT_FALSE(j.contains(QStringLiteral("description")));
    EXPECT_FALSE(j.contains(QStringLiteral("outputSchema")));
    EXPECT_FALSE(j.contains(QStringLiteral("annotations")));
}

TEST(ToolDefinition, ToJsonAllFields)
{
    ToolDefinition def;
    def.name = QStringLiteral("t");
    def.title = QStringLiteral("Title");
    def.description = QStringLiteral("Desc");
    def.inputSchema = QJsonObject{ { QStringLiteral("type"), QStringLiteral("object") },
                                   { QStringLiteral("properties"), QJsonObject() } };
    def.outputSchema = QJsonObject{ { QStringLiteral("type"), QStringLiteral("object") } };
    def.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    const QJsonObject j = def.toJson();
    EXPECT_EQ(j.value(QStringLiteral("title")).toString(), QStringLiteral("Title"));
    EXPECT_EQ(j.value(QStringLiteral("description")).toString(), QStringLiteral("Desc"));
    EXPECT_TRUE(j.value(QStringLiteral("inputSchema"))
                        .toObject()
                        .contains(QStringLiteral("properties")));
    EXPECT_TRUE(j.contains(QStringLiteral("outputSchema")));
    EXPECT_TRUE(j.value(QStringLiteral("annotations"))
                        .toObject()
                        .value(QStringLiteral("readOnlyHint"))
                        .toBool());
}

TEST(ToolResult, TextAndError)
{
    const QJsonObject t = ToolResult::text(QStringLiteral("hi")).toJson();
    EXPECT_FALSE(t.contains(QStringLiteral("isError")));
    EXPECT_EQ(t.value(QStringLiteral("content"))
                      .toArray()
                      .at(0)
                      .toObject()
                      .value(QStringLiteral("text"))
                      .toString(),
              QStringLiteral("hi"));

    const ToolResult e = ToolResult::error(QStringLiteral("bad"));
    EXPECT_TRUE(e.isError());
    EXPECT_TRUE(e.toJson().value(QStringLiteral("isError")).toBool());
    EXPECT_EQ(e.content().size(), 1);
}

TEST(ToolResult, AMovedFromResultIsStillUsable)
{
    ToolResult r = ToolResult::text(QStringLiteral("x"));
    // NOLINTNEXTLINE(performance-move-const-arg): a move, as a caller would write it
    const ToolResult s = std::move(r);
    EXPECT_EQ(s.content().size(), 1);
    // NOLINTNEXTLINE(bugprone-use-after-move,hicpp-invalid-access-moved): what this checks
    r.addText(QStringLiteral("y"));
    EXPECT_FALSE(r.isError());
    EXPECT_FALSE(r.toJson().isEmpty());
}

TEST(ToolResult, ImageIsBase64)
{
    const QJsonObject img =
            ToolResult::image(QByteArray("\x01\x02", 2), QStringLiteral("image/png"))
                    .toJson()
                    .value(QStringLiteral("content"))
                    .toArray()
                    .at(0)
                    .toObject();
    EXPECT_EQ(img.value(QStringLiteral("type")).toString(), QStringLiteral("image"));
    EXPECT_EQ(img.value(QStringLiteral("data")).toString(), QStringLiteral("AQI="));
    EXPECT_EQ(img.value(QStringLiteral("mimeType")).toString(), QStringLiteral("image/png"));
}

TEST(ToolResult, StructuredAddsTextAndBuilderChains)
{
    const QJsonObject obj{ { QStringLiteral("a"), 1 } };
    ToolResult r = ToolResult::structured(obj);
    r.addContent(QJsonObject{ { QStringLiteral("type"), QStringLiteral("resource") } })
            .setError(false);
    const QJsonObject j = r.toJson();
    EXPECT_EQ(j.value(QStringLiteral("structuredContent")).toObject(), obj);
    const QJsonArray content = j.value(QStringLiteral("content")).toArray();
    ASSERT_EQ(content.size(), 2);
    EXPECT_EQ(QJsonDocument::fromJson(
                      content.at(0).toObject().value(QStringLiteral("text")).toString().toUtf8())
                      .object(),
              obj);
    EXPECT_FALSE(r.isError());
}

TEST(ResourceDefinition, ToJson)
{
    ResourceDefinition def;
    def.uri = QStringLiteral("app://x");
    QJsonObject j = def.toJson();
    EXPECT_EQ(j.value(QStringLiteral("name")).toString(),
              QStringLiteral("app://x")); // name falls back to uri
    EXPECT_FALSE(j.contains(QStringLiteral("mimeType")));

    def.name = QStringLiteral("x");
    def.title = QStringLiteral("X");
    def.description = QStringLiteral("d");
    def.mimeType = QStringLiteral("text/plain");
    j = def.toJson();
    EXPECT_EQ(j.value(QStringLiteral("name")).toString(), QStringLiteral("x"));
    EXPECT_EQ(j.value(QStringLiteral("title")).toString(), QStringLiteral("X"));
    EXPECT_EQ(j.value(QStringLiteral("description")).toString(), QStringLiteral("d"));
    EXPECT_EQ(j.value(QStringLiteral("mimeType")).toString(), QStringLiteral("text/plain"));
}

TEST(ResourceContents, Factories)
{
    const ResourceContents t = ResourceContents::fromText(QStringLiteral("abc"));
    EXPECT_FALSE(t.isBinary);
    EXPECT_EQ(t.mimeType, QStringLiteral("text/plain"));
    const ResourceContents b =
            ResourceContents::fromBlob("xyz", QStringLiteral("application/octet-stream"));
    EXPECT_TRUE(b.isBinary);
    EXPECT_EQ(b.blob, QByteArray("xyz"));
}

TEST(Event, JsonAndLine)
{
    Event e;
    e.sequence = 7;
    e.timestamp = QDateTime(QDate(2026, 1, 2), QTime(3, 4, 5, 6));
    e.source = QStringLiteral("log");
    e.level = LogLevel::Warning;
    e.message = QStringLiteral("boom");
    QJsonObject j = e.toJson();
    EXPECT_EQ(j.value(QStringLiteral("sequence")).toInt(), 7);
    EXPECT_EQ(j.value(QStringLiteral("level")).toString(), QStringLiteral("warning"));
    EXPECT_FALSE(j.contains(QStringLiteral("category")));
    EXPECT_FALSE(j.contains(QStringLiteral("data")));
    EXPECT_EQ(e.toLine(), QStringLiteral("#7 03:04:05.006 warning log: boom"));

    e.category = QStringLiteral("net");
    e.data = QJsonObject{ { QStringLiteral("k"), 1 } };
    j = e.toJson();
    EXPECT_EQ(j.value(QStringLiteral("category")).toString(), QStringLiteral("net"));
    EXPECT_TRUE(j.contains(QStringLiteral("data")));
    EXPECT_EQ(e.toLine(), QStringLiteral("#7 03:04:05.006 warning log[net]: boom {\"k\":1}"));
}

TEST(Schema, BuildsArgumentSchemas)
{
    // The example from schema.h's documentation, compiled as written.
    const QJsonObject s = Sonde::Schema::object(
            {
                    { "name", Sonde::Schema::property(JsonType::String, "Who to greet.") },
                    { "times",
                      Sonde::Schema::property(JsonType::Integer, "How often (default 1).") },
                    { "style",
                      Sonde::Schema::enumProperty({ "plain", "loud" },
                                                  "Greeting style (default plain).") },
                    { "tags",
                      Sonde::Schema::arrayProperty(
                              Sonde::Schema::property(JsonType::String, "A tag."), "Tags.") },
                    { "extra", Sonde::Schema::anyProperty("Anything.") },
            },
            { "name" });
    EXPECT_EQ(s.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    EXPECT_EQ(s.value(QStringLiteral("required")).toArray(), QJsonArray{ QStringLiteral("name") });
    const QJsonObject props = s.value(QStringLiteral("properties")).toObject();
    EXPECT_EQ(props.value(QStringLiteral("times"))
                      .toObject()
                      .value(QStringLiteral("type"))
                      .toString(),
              QStringLiteral("integer"));
    EXPECT_EQ(props.value(QStringLiteral("style"))
                      .toObject()
                      .value(QStringLiteral("enum"))
                      .toArray()
                      .size(),
              2);
    EXPECT_EQ(props.value(QStringLiteral("tags"))
                      .toObject()
                      .value(QStringLiteral("items"))
                      .toObject()
                      .value(QStringLiteral("type"))
                      .toString(),
              QStringLiteral("string"));
    EXPECT_FALSE(props.value(QStringLiteral("extra")).toObject().contains(QStringLiteral("type")));
    EXPECT_FALSE(Sonde::Schema::object({ }).contains(QStringLiteral("required")));
    EXPECT_FALSE(Sonde::Schema::arrayProperty({ }, QStringLiteral("x"))
                         .contains(QStringLiteral("items")));
}
