// The tool catalogue's names and size (design 0027): what every session pays for.

#include "guifixture.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QRegularExpression>

#include <algorithm>

using namespace Sonde;
using namespace SondeTest;

namespace {

/// @brief The whole tool list, compact, at most this many bytes (about 7,250 tokens).
constexpr qsizetype kMaxListBytes = 29000;
/// @brief No one tool larger than this.
constexpr qsizetype kMaxToolBytes = 1700;
/// @brief The server's instructions, at most this many bytes.
constexpr qsizetype kMaxInstructionsBytes = 3500;

/// @brief Compact JSON size of @p value.
qsizetype bytes(const QJsonValue &value)
{
    return value.isArray() ? QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact).size()
                           : QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact).size();
}

/// @brief The tools, largest first, as "name bytes" lines: printed when a limit is exceeded.
std::string sizeTable(const QJsonArray &tools)
{
    QList<QPair<qsizetype, QString>> sizes;
    for (const auto &t : tools)
        sizes.append({ bytes(t), t.toObject().value(QStringLiteral("name")).toString() });
    std::sort(sizes.begin(), sizes.end(),
              [](const auto &a, const auto &b) { return a.first > b.first; });
    QString table;
    for (const auto &[size, name] : std::as_const(sizes))
        table += QStringLiteral("  %1 %2\n").arg(name, -24).arg(size);
    return table.toStdString();
}

} // namespace

TEST_F(GuiTest, ToolCatalogueStaysWithinItsBudget)
{
    // Every tool installStandardTools() and installQmlTools() register. A limit may be raised,
    // in the commit of the tool that needs it, so that the growth is a decision.
    const QJsonArray tools = client->request(QStringLiteral("tools/list"))
                                     .value(QStringLiteral("result"))
                                     .toObject()
                                     .value(QStringLiteral("tools"))
                                     .toArray();
    ASSERT_GE(tools.size(), 37);
    EXPECT_LE(bytes(tools), kMaxListBytes) << "the tool list is " << bytes(tools) << " bytes:\n"
                                           << sizeTable(tools);
    for (const auto &t : tools) {
        EXPECT_LE(bytes(t), kMaxToolBytes)
                << t.toObject().value(QStringLiteral("name")).toString().toStdString() << " is "
                << bytes(t) << " bytes";
    }
    EXPECT_LE(server.instructions().size(), kMaxInstructionsBytes);
}

TEST_F(GuiTest, ToolNamesFollowTheRule)
{
    // <group>_<verb>, in the groups of design 0027.
    static const QRegularExpression rule(
            QStringLiteral("^(app|window|object|layout|model|action|input|state|signal|event|qml|"
                           "ui)(_[a-z]+)+$"));
    const QJsonArray tools = client->request(QStringLiteral("tools/list"))
                                     .value(QStringLiteral("result"))
                                     .toObject()
                                     .value(QStringLiteral("tools"))
                                     .toArray();
    for (const auto &t : tools) {
        const QString toolName = t.toObject().value(QStringLiteral("name")).toString();
        EXPECT_TRUE(rule.match(toolName).hasMatch()) << toolName.toStdString();
    }
}

TEST_F(GuiTest, AppInfoSaysWhichCatalogueThisIs)
{
    const QJsonObject info =
            call(QStringLiteral("app_info")).value(QStringLiteral("structuredContent")).toObject();
    EXPECT_EQ(info.value(QStringLiteral("toolCatalogue")).toInt(), 2);
    EXPECT_FALSE(info.value(QStringLiteral("sondeVersion")).toString().isEmpty());
}
