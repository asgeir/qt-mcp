/// @file main.cpp
/// @brief A harbour chart in a Graphics View, with the Sonde debug server embedded: plain
///        QGraphicsItems, labels painted in parts, a QGraphicsObject, a text item and a
///        proxied line edit (design 0052).

#include <sonde/guitools.h>
#include <sonde/objecttree.h>
#include <sonde/server.h>
#include <sonde/standin.h>
#include <sonde/widgetsintegration.h>

#include <QtCore/QCommandLineParser>
#include <QtGui/QPainter>
#include <QtWidgets/QApplication>
#include <QtWidgets/QGraphicsObject>
#include <QtWidgets/QGraphicsProxyWidget>
#include <QtWidgets/QGraphicsScene>
#include <QtWidgets/QGraphicsTextItem>
#include <QtWidgets/QGraphicsView>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMainWindow>

#include <array>
#include <utility>

namespace {

/// @brief A boat: a plain QGraphicsItem, not a QObject.
class Boat : public QGraphicsItem
{
public:
    /// @brief The item type the example registers a name for, so the tools name boats
    ///        without RTTI too.
    static constexpr int kType = UserType + 1;

    /// @brief A boat called @p name, of @p length metres.
    Boat(QString name, int length) : m_name(std::move(name)), m_length(length)
    {
        setFlag(ItemIsSelectable);
        setFlag(ItemIsFocusable);
        setToolTip(m_name);
    }
    /// @brief See kType.
    int type() const override { return kType; }
    /// @brief The hull.
    QRectF boundingRect() const override
    {
        return { -m_length / 2.0, -6, static_cast<double>(m_length), 12 };
    }
    /// @brief Draws the hull, highlighted when selected.
    void paint(QPainter *painter, const QStyleOptionGraphicsItem * /*option*/,
               QWidget * /*widget*/) override
    {
        painter->setBrush(isSelected() ? QColor(0xe0, 0xa0, 0x20) : QColor(0x3a, 0x6e, 0xa5));
        painter->drawRoundedRect(boundingRect(), 5, 5);
    }
    /// @brief The boat's name.
    QString name() const { return m_name; }
    /// @brief Its speed in knots, which the label shows.
    double speed = 0;

private:
    QString m_name; ///< Its name.
    int m_length; ///< Its length in metres.
};

/// @brief A boat's label: one item that paints three fields (name, speed, berth). The tools
///        see the fields because main() gives them stand-ins.
class BoatLabel : public QGraphicsItem
{
public:
    /// @brief The item type the example registers a name for.
    static constexpr int kType = UserType + 2;
    /// @brief The fields, in the order painted.
    enum Field { Name, Speed, Berth };
    /// @brief A label for @p boat, whose berth is @p berth.
    BoatLabel(Boat *boat, QString berth)
        : QGraphicsItem(boat), m_boat(boat), m_berth(std::move(berth))
    {
        setPos(0, -28);
    }
    /// @brief See kType.
    int type() const override { return kType; }
    /// @brief Where the label is drawn.
    QRectF boundingRect() const override { return { -40, -14, 120, 28 }; }
    /// @brief Where field @p f is drawn, in the label's coordinates.
    static QRectF fieldRect(Field f) { return { -38 + 40.0 * static_cast<int>(f), -12, 38, 24 }; }
    /// @brief What field @p f says.
    QString fieldText(Field f) const
    {
        switch (f) {
        case Name:
            return m_boat->name();
        case Speed:
            return QStringLiteral("%1 kn").arg(m_boat->speed, 0, 'f', 1);
        case Berth:
            return m_berth;
        }
        return { };
    }
    /// @brief Draws the three fields.
    void paint(QPainter *painter, const QStyleOptionGraphicsItem * /*option*/,
               QWidget * /*widget*/) override
    {
        painter->setBrush(QColor(255, 255, 240));
        painter->drawRect(boundingRect().adjusted(1, 1, -1, -1));
        for (const Field f : { Name, Speed, Berth })
            painter->drawText(fieldRect(f), Qt::AlignCenter, fieldText(f));
    }
    /// @brief The berth, which an agent may change through its stand-in.
    QString berth() const { return m_berth; }
    /// @brief Sets the berth.
    void setBerth(QString berth)
    {
        m_berth = std::move(berth);
        update();
    }

private:
    Boat *m_boat; ///< Whose label it is.
    QString m_berth; ///< Where the boat is berthed.
};

/// @brief A lighthouse: a QGraphicsObject, so a QObject already, with a property of its own.
class Lighthouse : public QGraphicsObject
{
    Q_OBJECT
    /// @brief Whether the light is on.
    Q_PROPERTY(bool lit READ lit WRITE setLit NOTIFY litChanged)

public:
    Lighthouse() { setObjectName(QStringLiteral("lighthouse")); }
    /// @brief The tower.
    QRectF boundingRect() const override { return { -8, -30, 16, 30 }; }
    /// @brief Draws the tower, and the light when it is on.
    void paint(QPainter *painter, const QStyleOptionGraphicsItem * /*option*/,
               QWidget * /*widget*/) override
    {
        painter->setBrush(QColor(0xd0, 0x42, 0x3a));
        painter->drawRect(boundingRect());
        if (m_lit) {
            painter->setBrush(Qt::yellow);
            painter->drawEllipse(QPointF(0, -26), 4, 4);
        }
    }
    /// @brief See the property.
    bool lit() const { return m_lit; }
    /// @brief See the property.
    void setLit(bool lit)
    {
        if (lit == m_lit)
            return;
        m_lit = lit;
        update();
        Q_EMIT litChanged();
    }

Q_SIGNALS:
    /// @brief The light went on or off.
    void litChanged();

private:
    bool m_lit = true; ///< See the property.
};

/// @brief The labels' fields as stand-ins, so an agent can find "the speed of the Freyja"
///        and click a field (design 0052): the few lines an application writes for parts it
///        paints itself.
void exposeLabelFields()
{
    Sonde::ObjectTree::addChildrenProvider(
            QStringLiteral("graphics-scene.label-fields"),
            [](QObject *object) -> std::optional<QObjectList> {
                // The labels' own stand-ins are Sonde's; find which label this is from the
                // class Sonde gave it, then reach the item through its key.
                if (!Sonde::ObjectTree::isOfClass(object, QStringLiteral("BoatLabel")))
                    return std::nullopt;
                const auto key = Sonde::ObjectTree::standInKey(object);
                if (!key)
                    return std::nullopt;
                // NOLINTNEXTLINE(performance-no-int-to-ptr): the label's own key, from Sonde
                auto *label = reinterpret_cast<BoatLabel *>(*key);
                QObjectList fields;
                static const std::array<const char *, 3> names{ "name", "speed", "berth" };
                for (const BoatLabel::Field f :
                     { BoatLabel::Name, BoatLabel::Speed, BoatLabel::Berth }) {
                    Sonde::StandInFacts facts;
                    facts.className = QStringLiteral("LabelField");
                    facts.objectName = QLatin1StringView(names.at(f));
                    facts.properties = [label, f] {
                        return QVariantMap{ { QStringLiteral("text"), label->fieldText(f) } };
                    };
                    if (f == BoatLabel::Berth) {
                        facts.setProperty = [label](const QString &name, const QVariant &value) {
                            if (name != QLatin1StringView("text"))
                                return false;
                            label->setBerth(value.toString());
                            return true;
                        };
                    }
                    facts.rect = [f] { return BoatLabel::fieldRect(f); };
                    fields << Sonde::ObjectTree::standIn(object, f, facts);
                }
                return fields;
            });
}

} // namespace

/// @brief Shows the harbour chart and starts the Sonde server; `--boats N` adds N boats.
int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("graphics-scene"));
    QCommandLineParser parser;
    parser.addHelpOption();
    const QCommandLineOption boatsOption(QStringLiteral("boats"),
                                         QStringLiteral("How many extra boats to add."),
                                         QStringLiteral("n"), QStringLiteral("0"));
    parser.addOption(boatsOption);
    parser.process(app);

    auto *scene = new QGraphicsScene(-300, -200, 600, 400, &app);
    scene->setObjectName(QStringLiteral("harbour"));
    scene->setBackgroundBrush(QColor(0xcf, 0xe4, 0xf2));

    auto *title = scene->addText(QStringLiteral("Harbour"));
    title->setPos(-290, -195);

    struct Berth
    {
        const char *name = nullptr;
        int length = 0;
        QPointF pos;
        const char *berth = nullptr;
        double speed = 0;
    };
    static const std::array<Berth, 3> boats{ {
            { "Freyja", 40, { -150, 60 }, "B4", 0.0 },
            { "Skadi", 60, { 40, -20 }, "C1", 6.5 },
            { "Njord", 30, { 180, 110 }, "A2", 2.0 },
    } };
    for (const Berth &b : boats) {
        auto *boat = new Boat(QLatin1StringView(b.name), b.length);
        boat->speed = b.speed;
        boat->setPos(b.pos);
        new BoatLabel(boat, QLatin1StringView(b.berth));
        scene->addItem(boat);
    }
    // More boats, for trying a large scene.
    const int extra = parser.value(boatsOption).toInt();
    for (int i = 0; i < extra; ++i) {
        auto *boat = new Boat(QStringLiteral("Boat %1").arg(i), 10);
        boat->setPos(-280 + (i % 56) * 10, 150 + (i / 56) % 5 * 8);
        scene->addItem(boat);
    }

    auto *lighthouse = new Lighthouse;
    lighthouse->setPos(250, -150);
    scene->addItem(lighthouse);

    auto *search = new QLineEdit;
    search->setObjectName(QStringLiteral("boatSearch"));
    search->setPlaceholderText(QStringLiteral("Find a boat"));
    QGraphicsProxyWidget *proxy = scene->addWidget(search);
    proxy->setPos(100, -195);

    QMainWindow window;
    window.setObjectName(QStringLiteral("chartWindow"));
    window.setWindowTitle(QStringLiteral("Harbour chart"));
    auto *view = new QGraphicsView(scene);
    view->setObjectName(QStringLiteral("chart"));
    view->setRenderHint(QPainter::Antialiasing);
    window.setCentralWidget(view);
    window.resize(680, 460);
    window.show();

    Sonde::Server mcp;
    Sonde::installWidgetsIntegration();
    Sonde::installStandardTools(mcp);
    // Without RTTI, this is how the tools know a boat is a Boat; with RTTI it does no harm.
    Sonde::nameGraphicsItemType(Boat::kType, QStringLiteral("Boat"));
    Sonde::nameGraphicsItemType(BoatLabel::kType, QStringLiteral("BoatLabel"));
    exposeLabelFields();
    mcp.listenFromEnvironment();

    return QApplication::exec();
}

#include "main.moc"
