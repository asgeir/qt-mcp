/// @file fuzz_json_variant.cpp
/// @brief Fuzzes QVariant/JSON conversion and object-spec lookup.
///
/// The first byte picks a target type; the rest is JSON converted to that
/// type with jsonToVariant() and back with variantToJson(). The same bytes are
/// also used as an object spec for ObjectTree::find().

#include <sonde/objecttree.h>

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QJsonDocument>
#include <QtCore/QPoint>
#include <QtCore/QRect>
#include <QtCore/QSize>
#include <QtCore/QUrl>

#include <array>
#include <cstdint>

namespace {

/// @brief The application and a small object tree to search.
struct Fixture
{
    int argc = 1; ///< For QCoreApplication.
    std::array<char, 5> arg0{ "fuzz" }; ///< Program name.
    std::array<char *, 2> argv{ arg0.data(), nullptr }; ///< For QCoreApplication.
    QCoreApplication app{ argc, argv.data() }; ///< Needed by QObject trees.
    QObject root; ///< Root of the test tree (a child of the application).

    /// @brief Builds root > {panel > {ok, cancel}}.
    Fixture()
    {
        root.setParent(&app);
        root.setObjectName(QStringLiteral("root"));
        auto *panel = new QObject(&root);
        panel->setObjectName(QStringLiteral("panel"));
        for (const char *name : { "ok", "cancel" }) {
            auto *o = new QObject(panel);
            o->setObjectName(QString::fromLatin1(name));
            o->setProperty("text", QString::fromLatin1(name).toUpper());
        }
    }
};

/// @brief The fixture, created on first use.
Fixture &fixture()
{
    static Fixture f;
    return f;
}

/// @brief The types inputs are converted to.
const std::array<QMetaType, 20> &types()
{
    static const std::array<QMetaType, 20> t{
        QMetaType::fromType<int>(),           QMetaType::fromType<double>(),
        QMetaType::fromType<bool>(),          QMetaType::fromType<qlonglong>(),
        QMetaType::fromType<QString>(),       QMetaType::fromType<QByteArray>(),
        QMetaType::fromType<QStringList>(),   QMetaType::fromType<QVariantList>(),
        QMetaType::fromType<QVariantMap>(),   QMetaType::fromType<QVariant>(),
        QMetaType::fromType<QPoint>(),        QMetaType::fromType<QPointF>(),
        QMetaType::fromType<QSize>(),         QMetaType::fromType<QSizeF>(),
        QMetaType::fromType<QRect>(),         QMetaType::fromType<QRectF>(),
        QMetaType::fromType<QUrl>(),          QMetaType::fromType<QDateTime>(),
        QMetaType::fromType<Qt::Alignment>(), QMetaType::fromType<QObject *>(),
    };
    return t;
}

} // namespace

/// @brief libFuzzer entry point.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    (void)fixture();
    if (size == 0)
        return 0;
    const QMetaType type = types().at(data[0] % types().size());
    const QByteArray json(reinterpret_cast<const char *>(data + 1),
                          static_cast<qsizetype>(size - 1));

    const QJsonDocument doc = QJsonDocument::fromJson("[" + json + "]");
    const QJsonValue value = doc.array().at(0);
    QVariant converted;
    QString error;
    if (Sonde::ObjectTree::jsonToVariant(value, type, &converted, &error))
        (void)Sonde::ObjectTree::variantToJson(converted);
    (void)Sonde::ObjectTree::variantToJson(value.toVariant()); // arbitrarily nested lists and maps

    QString spec;
    (void)Sonde::ObjectTree::find(QString::fromUtf8(json), &spec);
    return 0;
}
