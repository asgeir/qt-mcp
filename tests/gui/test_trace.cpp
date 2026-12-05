// The session trace, SONDE_TRACE (design 0056): every request and reply, in order, with the
// images saved beside it.

#include "guifixture.h"

#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QTemporaryDir>
#include <QtGui/QImage>

using namespace SondeTest;

namespace {

/// @brief The trace's lines, as JSON objects.
QList<QJsonObject> traceLines(const QString &path)
{
    QList<QJsonObject> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (!line.isEmpty())
            out << QJsonDocument::fromJson(line).object();
    }
    return out;
}

} // namespace

TEST_F(GuiTest, ATraceHasEveryRequestAndReplyWithItsImages)
{
    const QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("session.jsonl"));
    qputenv("SONDE_TRACE", path.toLocal8Bit());
    Sonde::Server traced;
    qunsetenv("SONDE_TRACE");
    Sonde::installStandardTools(traced);
    const QString socket = uniqueName(QStringLiteral("trace"));
    ASSERT_TRUE(traced.listenLocal(socket));
    {
        LocalClient tracedClient(socket);
        tracedClient.initialize();
        tracedClient.callToolText(QStringLiteral("object_inspect"),
                                  { { QStringLiteral("object"), QStringLiteral("button") } });
        tracedClient.callToolText(QStringLiteral("window_screenshot"),
                                  { { QStringLiteral("window"), QStringLiteral("Form Window") } });
    }

    const QList<QJsonObject> lines = traceLines(path);
    QStringList seen;
    for (const QJsonObject &line : lines) {
        const QJsonObject message = line.value(QStringLiteral("message")).toObject();
        const QString kind = line.value(QStringLiteral("kind")).toString();
        seen << kind + u' '
                        + (kind == QLatin1StringView("request")
                                   ? message.value(QStringLiteral("method")).toString()
                                   : QString::number(message.value(QStringLiteral("id")).toInt()));
    }
    // Each request, then its reply; notifications have none.
    EXPECT_EQ(seen,
              (QStringList{ QStringLiteral("request initialize"), QStringLiteral("reply 1"),
                            QStringLiteral("request notifications/initialized"),
                            QStringLiteral("request tools/call"), QStringLiteral("reply 2"),
                            QStringLiteral("request tools/call"), QStringLiteral("reply 3") }))
            << seen.join(QStringLiteral(", ")).toStdString();

    // The screenshot's image is a file beside the trace, named in the line, not inlined.
    ASSERT_FALSE(lines.isEmpty());
    const QJsonArray content = lines.last()
                                       .value(QStringLiteral("message"))
                                       .toObject()
                                       .value(QStringLiteral("result"))
                                       .toObject()
                                       .value(QStringLiteral("content"))
                                       .toArray();
    QString file;
    for (const auto &block : content) {
        if (block.toObject().value(QStringLiteral("type")) == QLatin1StringView("image")) {
            EXPECT_FALSE(block.toObject().contains(QStringLiteral("data")));
            file = block.toObject().value(QStringLiteral("file")).toString();
        }
    }
    EXPECT_EQ(file, QStringLiteral("session-images/1.png"));
    EXPECT_FALSE(QImage(dir.filePath(file)).isNull());
}
