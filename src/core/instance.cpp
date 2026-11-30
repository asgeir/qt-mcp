/// @file instance.cpp
/// @brief The instance key and the `{instance}` placeholder (design 0018).

#include "instance_p.h"
#include "qtmcp_wordlist_p.h"

#include <qtmcp/instance.h>

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>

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

std::optional<QString> expandHttp(const QString &value, QString *error)
{
    static const QRegularExpression re(QStringLiteral(R"(\{instance(?::(\d+)-(\d+))?\})"));
    const QRegularExpressionMatch m = re.match(value);
    if (!m.hasMatch())
        return value;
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
    const quint64 port = low + keyBits(path) % (quint64{ high } - low + 1);
    QString out = value;
    return out.replace(m.capturedStart(), m.capturedLength(), QString::number(port));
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
