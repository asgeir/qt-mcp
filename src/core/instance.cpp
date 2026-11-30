/// @file instance.cpp
/// @brief The instance key and the `{instance}` placeholder (design 0018).

#include "instance_p.h"
#include "qtmcp_wordlist_p.h"

#include <qtmcp/instance.h>

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>
#include <QtNetwork/QTcpServer>

namespace QtMcp {

namespace Instance {

quint64 keyBits(const QString &path)
{
    const QByteArray d = QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1);
    quint64 v = 0;
    for (int i = 0; i < 5; ++i)
        v = (v << 8U) | quint64{ static_cast<quint8>(d.at(i)) };
    return v >> 7U; // the first 33 of those 40 bits
}

QString expandLocal(const QString &value)
{
    QString out = value;
    return out.replace(QStringLiteral("{instance}"), instanceKey());
}

namespace {

/// @brief `{instance}` or `{instance:<low>-<high>}`.
const QRegularExpression &placeholder()
{
    static const QRegularExpression re(QStringLiteral(R"(\{instance(?::(\d+)-(\d+))?\})"));
    return re;
}

} // namespace

std::optional<PortRange> portRange(const QString &value, QString *error)
{
    error->clear();
    const QRegularExpressionMatch m = placeholder().match(value);
    if (!m.hasMatch())
        return std::nullopt;
    uint low = kDefaultPortLow;
    uint high = kDefaultPortHigh;
    if (m.hasCaptured(1)) {
        low = m.captured(1).toUInt();
        high = m.captured(2).toUInt();
        if (low == 0 || high > 65535 || low > high) {
            *error = QStringLiteral("invalid port range in %1").arg(m.captured(0));
            return std::nullopt;
        }
    }
    const QString path = QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath();
    const quint64 first = low + keyBits(path) % (quint64{ high } - low + 1);
    return PortRange{ static_cast<quint16>(low), static_cast<quint16>(high),
                      static_cast<quint16>(first) };
}

quint16 freePort(const QHostAddress &host, const PortRange &range)
{
    const uint size = uint{ range.high } - range.low + 1;
    for (uint i = 0; i < size; ++i) {
        const auto port = static_cast<quint16>(range.low + (range.first - range.low + i) % size);
        QTcpServer probe;
        if (probe.listen(host, port))
            return port; // closed again when probe goes; listenHttp() takes it next
    }
    return 0;
}

std::optional<QString> expandHttp(const QString &value, QString *error)
{
    const auto range = portRange(value, error);
    if (!range)
        return error->isEmpty() ? std::optional<QString>(value) : std::nullopt;
    QString out = value;
    return out.replace(placeholder(), QString::number(range->first));
}

} // namespace Instance

QString instanceKeyFor(const QString &path)
{
    const quint64 v = Instance::keyBits(path);
    constexpr quint64 kMask = 2047;
    return QStringLiteral("%1-%2-%3")
            .arg(QLatin1StringView(kBip39English.at((v >> 22U) & kMask)),
                 QLatin1StringView(kBip39English.at((v >> 11U) & kMask)),
                 QLatin1StringView(kBip39English.at(v & kMask)));
}

QString instanceKey()
{
    return instanceKeyFor(QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath());
}

} // namespace QtMcp
