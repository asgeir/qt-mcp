/// @file main.cpp
/// @brief "Pump Monitor": a sensor dashboard with a deliberate bug, used by the
///        walkthrough in notes/examples/packet-lag.md.

// This application contains a deliberate bug: the pump-2 alarm sometimes stays
// red long after the pressure is back to normal, and it gets worse the longer
// the application runs. It is the subject of a walkthrough; try to find the
// cause with QtMcp before reading the code. Start the hub, then the monitor:
//
//   python3 examples/pump-monitor/hub.py &
//   QTMCP_HTTP=8799 build/examples/pump-monitor/pump-monitor

#include <qtmcp/guitools.h>
#include <qtmcp/qmltools.h>
#include <qtmcp/server.h>
#include <qtmcp/widgetsintegration.h>

#include <QtCore/QDateTime>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLoggingCategory>
#include <QtCore/QTimer>
#include <QtNetwork/QTcpSocket>
#include <QtWidgets/QApplication>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QStatusBar>
#include <QtWidgets/QTableWidget>
#include <QtWidgets/QVBoxLayout>

Q_LOGGING_CATEGORY(lcHub, "pumps.hub")

/// @brief The connection to the sensor hub: parses packets and announces them.
class HubConnection : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int packetsReceived READ packetsReceived NOTIFY packetReceived)
    Q_PROPERTY(int lastSequence READ lastSequence NOTIFY packetReceived)
    Q_PROPERTY(bool connected READ isConnected NOTIFY connectedChanged)

public:
    /// @brief Connects to the hub at 127.0.0.1:@p port, retrying until it answers.
    explicit HubConnection(quint16 port, QObject *parent = nullptr) : QObject(parent), m_port(port)
    {
        setObjectName(QStringLiteral("hub"));
        m_socket.setObjectName(QStringLiteral("hubSocket"));
        m_socket.setParent(this);
        connect(&m_socket, &QTcpSocket::readyRead, this, &HubConnection::readPending);
        connect(&m_socket, &QTcpSocket::connected, this, [this] {
            qCInfo(lcHub) << "connected to hub on port" << m_port;
            Q_EMIT connectedChanged();
        });
        connect(&m_socket, &QTcpSocket::disconnected, this, &HubConnection::connectedChanged);
        connect(&m_socket, &QTcpSocket::errorOccurred, this, [this] {
            QTimer::singleShot(1000, this, [this] {
                m_socket.connectToHost(QStringLiteral("127.0.0.1"), m_port);
            });
        });
        m_socket.connectToHost(QStringLiteral("127.0.0.1"), m_port);
    }

    /// @brief Packets handled so far.
    int packetsReceived() const { return m_packets; }
    /// @brief The "seq" of the last packet handled.
    int lastSequence() const { return m_lastSequence; }
    /// @brief Whether the hub is connected.
    bool isConnected() const { return m_socket.state() == QAbstractSocket::ConnectedState; }

public Q_SLOTS:
    /// @brief Handles data from the hub.
    void readPending()
    {
        if (!m_socket.canReadLine())
            return;
        const QJsonObject packet = QJsonDocument::fromJson(m_socket.readLine()).object();
        ++m_packets;
        m_lastSequence = packet.value(QStringLiteral("seq")).toInt();
        qCDebug(lcHub) << "packet" << m_lastSequence
                       << packet.value(QStringLiteral("sensor")).toString()
                       << packet.value(QStringLiteral("value")).toDouble();
        Q_EMIT packetReceived(packet.toVariantMap());
    }

Q_SIGNALS:
    /// @brief A packet was handled: {seq, ts, sensor, value}.
    // NOLINTNEXTLINE(readability-inconsistent-declaration-parameter-name): moc names it _t1
    void packetReceived(const QVariantMap &packet);
    /// @brief The connection was made or lost.
    void connectedChanged();

private:
    quint16 m_port; ///< Hub port.
    QTcpSocket m_socket; ///< Connection to the hub.
    int m_packets = 0; ///< Packets handled.
    int m_lastSequence = 0; ///< Last "seq" handled.
};

/// @brief The dashboard: a table of sensors and the pump-2 alarm.
class MonitorWindow : public QMainWindow
{
public:
    /// @brief Builds the dashboard and follows @p hub.
    explicit MonitorWindow(HubConnection *hub)
        : m_table(new QTableWidget(0, 3)), m_alarm(new QLabel)
    {
        setObjectName(QStringLiteral("monitorWindow"));
        setWindowTitle(QStringLiteral("Pump Monitor"));
        auto *central = new QWidget;
        auto *layout = new QVBoxLayout(central);
        m_alarm->setObjectName(QStringLiteral("pump2Alarm"));
        m_alarm->setAlignment(Qt::AlignCenter);
        m_alarm->setMinimumHeight(48);
        m_table->setObjectName(QStringLiteral("sensorTable"));
        m_table->setHorizontalHeaderLabels({ QStringLiteral("Sensor"),
                                             QStringLiteral("Value (bar)"),
                                             QStringLiteral("Updated") });
        m_table->horizontalHeader()->setStretchLastSection(true);
        m_table->verticalHeader()->hide();
        layout->addWidget(m_alarm);
        layout->addWidget(m_table);
        setCentralWidget(central);
        resize(380, 260);
        setAlarm(false);

        connect(hub, &HubConnection::packetReceived, this, &MonitorWindow::showReading);
        connect(hub, &HubConnection::connectedChanged, this, [this, hub] {
            statusBar()->showMessage(hub->isConnected() ? QStringLiteral("Connected to hub")
                                                        : QStringLiteral("Waiting for hub..."));
        });
        statusBar()->showMessage(QStringLiteral("Waiting for hub..."));
    }

private:
    /// @brief Shows a packet's reading.
    void showReading(const QVariantMap &packet)
    {
        const QString sensor = packet.value(QStringLiteral("sensor")).toString();
        if (sensor == QLatin1StringView("hub"))
            return; // heartbeat
        const double value = packet.value(QStringLiteral("value")).toDouble();
        int row = 0;
        while (row < m_table->rowCount() && m_table->item(row, 0)->text() != sensor)
            ++row;
        if (row == m_table->rowCount()) {
            m_table->insertRow(row);
            m_table->setItem(row, 0, new QTableWidgetItem(sensor));
            m_table->setItem(row, 1, new QTableWidgetItem);
            m_table->setItem(row, 2, new QTableWidgetItem);
        }
        m_table->item(row, 1)->setText(QString::number(value, 'f', 1));
        m_table->item(row, 2)->setText(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")));
        if (sensor == QLatin1StringView("pump-2"))
            setAlarm(value > 8.0);
    }

    /// @brief Shows the pump-2 alarm as red (on) or green (off).
    void setAlarm(bool on)
    {
        m_alarm->setText(on ? QStringLiteral("PUMP 2 PRESSURE HIGH") : QStringLiteral("Pump 2 OK"));
        m_alarm->setStyleSheet(
                on ? QStringLiteral("background: #c62828; color: white; font-weight: bold;")
                   : QStringLiteral("background: #2e7d32; color: white;"));
    }

    QTableWidget *m_table; ///< One row per sensor.
    QLabel *m_alarm; ///< The pump-2 alarm.
};

/// @brief Starts the monitor with the QtMcp debug server (QTMCP_HTTP / QTMCP_LOCAL).
int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("pump-monitor"));

    QtMcp::Server mcp;
    QtMcp::installWidgetsIntegration();
    QtMcp::installStandardTools(mcp);
    QtMcp::installQmlTools(mcp); // qml_eval, qml_binding, ui_open_qml, ui_close
    mcp.listenFromEnvironment();

    const int port = qEnvironmentVariableIntValue("PUMP_HUB_PORT");
    HubConnection hub(static_cast<quint16>(port > 0 && port < 65536 ? port : 9555), &app);
    MonitorWindow window(&hub);
    window.show();
    return QApplication::exec();
}

#include "main.moc"
