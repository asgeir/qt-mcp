/// @file trace.cpp
/// @brief The session trace, `SONDE_TRACE` (design 0056).

#include "trace_p.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QMutexLocker>

namespace Sonde::Detail {

namespace {

/// @brief The file extension for an image of @p mimeType.
QString extensionFor(const QString &mimeType)
{
    return mimeType == QLatin1StringView("image/jpeg") ? QStringLiteral("jpg")
                                                       : QStringLiteral("png");
}

} // namespace

std::unique_ptr<Trace> Trace::fromEnvironment()
{
    const QString path = qEnvironmentVariable("SONDE_TRACE").trimmed();
    if (path.isEmpty())
        return nullptr;
    auto trace = open(path);
    if (!trace)
        qWarning("Sonde: SONDE_TRACE: can't write %s", qPrintable(path));
    return trace;
}

std::unique_ptr<Trace> Trace::open(const QString &path)
{
    auto file = std::make_unique<QFile>(path);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return nullptr;
    const QFileInfo info(path);
    QString base = info.fileName();
    if (base.endsWith(QLatin1StringView(".jsonl")))
        base.chop(6);
    const QString images = info.dir().filePath(base + QStringLiteral("-images"));
    return std::unique_ptr<Trace>(new Trace(std::move(file), images));
}

Trace::Trace(std::unique_ptr<QFile> file, QString images)
    : m_file(std::move(file)), m_images(std::move(images))
{
    m_imagesName = QFileInfo(m_images).fileName();
    m_clock.start();
}

void Trace::request(const QString &session, const QJsonObject &message)
{
    write(QStringLiteral("request"), session, message);
}

void Trace::reply(const QString &session, const QJsonObject &message)
{
    write(QStringLiteral("reply"), session, message);
}

void Trace::write(const QString &kind, const QString &session, const QJsonObject &message)
{
    const QMutexLocker lock(&m_mutex);
    const QJsonObject line{ { QStringLiteral("ms"), m_clock.elapsed() },
                            { QStringLiteral("kind"), kind },
                            { QStringLiteral("session"), session },
                            { QStringLiteral("message"), withImagesSaved(message) } };
    m_file->write(QJsonDocument(line).toJson(QJsonDocument::Compact));
    m_file->write("\n");
    m_file->flush();
}

QJsonObject Trace::withImagesSaved(QJsonObject message)
{
    QJsonObject result = message.value(QStringLiteral("result")).toObject();
    QJsonArray content;
    bool changed = false;
    for (const auto &item : result.value(QStringLiteral("content")).toArray()) {
        QJsonObject block = item.toObject();
        if (block.value(QStringLiteral("type")) != QLatin1StringView("image")
            || !block.contains(QStringLiteral("data"))) {
            content.append(block);
            continue;
        }
        const QByteArray data =
                QByteArray::fromBase64(block.value(QStringLiteral("data")).toString().toLatin1());
        const QString name =
                QStringLiteral("%1.%2")
                        .arg(++m_imageCount)
                        .arg(extensionFor(block.value(QStringLiteral("mimeType")).toString()));
        QDir().mkpath(m_images);
        QFile image(QDir(m_images).filePath(name));
        if (image.open(QIODevice::WriteOnly))
            image.write(data);
        block.remove(QStringLiteral("data"));
        block.insert(QStringLiteral("file"), m_imagesName + u'/' + name);
        content.append(block);
        changed = true;
    }
    if (changed) {
        result.insert(QStringLiteral("content"), content);
        message.insert(QStringLiteral("result"), result);
    }
    return message;
}

} // namespace Sonde::Detail
