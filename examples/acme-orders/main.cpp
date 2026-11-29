/// @file main.cpp
/// @brief "Acme Orders": an order form with a deliberate bug, used by the
///        debugging walkthrough in notes/examples/invisible-overlay.md.

// This application contains a deliberate bug: after a coupon is applied,
// clicking "Place order" stops working (the Ctrl+Return shortcut still works).
// It is the subject of a walkthrough; try to find the cause with QtMcp before
// reading the code. Run it with MCP enabled:
//
//   QTMCP_HTTP=8799 examples/acme-orders/acme-orders

#include <qtmcp/guitools.h>
#include <qtmcp/server.h>
#include <qtmcp/widgetsintegration.h>

#include <QtCore/QLoggingCategory>
#include <QtCore/QTimer>
#include <QtGui/QShortcut>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QStatusBar>
#include <QtWidgets/QVBoxLayout>

Q_LOGGING_CATEGORY(lcOrder, "acme.order")

/// @brief The order form: quantity, coupon, total and a "Place order" button.
class OrderWindow : public QMainWindow
{
public:
    /// @brief Builds the form.
    OrderWindow()
        : m_quantity(new QSpinBox)
        , m_coupon(new QLineEdit)
        , m_total(new QLabel)
    {
        setObjectName(QStringLiteral("orderWindow"));
        setWindowTitle(QStringLiteral("Acme Orders"));

        auto *central = new QWidget;
        auto *form = new QFormLayout;

        m_quantity->setObjectName(QStringLiteral("quantity"));
        m_quantity->setRange(1, 99);
        form->addRow(QStringLiteral("Quantity:"), m_quantity);

        auto *couponRow = new QHBoxLayout;
        m_coupon->setObjectName(QStringLiteral("couponEdit"));
        m_coupon->setPlaceholderText(QStringLiteral("Coupon code"));
        auto *apply = new QPushButton(QStringLiteral("Apply"));
        apply->setObjectName(QStringLiteral("applyCoupon"));
        couponRow->addWidget(m_coupon);
        couponRow->addWidget(apply);
        form->addRow(QStringLiteral("Coupon:"), couponRow);

        m_total->setObjectName(QStringLiteral("totalLabel"));
        form->addRow(QStringLiteral("Total:"), m_total);

        m_placeOrder = new QPushButton(QStringLiteral("Place order"));
        m_placeOrder->setObjectName(QStringLiteral("placeOrder"));
        m_placeOrder->setMinimumHeight(40);

        auto *layout = new QVBoxLayout(central);
        layout->addLayout(form);
        layout->addStretch();
        layout->addWidget(m_placeOrder);
        setCentralWidget(central);

        // Transient "toast" notification, floating over the action area.
        m_toast = new QLabel(central);
        m_toast->setObjectName(QStringLiteral("toast"));
        m_toast->setAlignment(Qt::AlignCenter);
        m_toast->setStyleSheet(QStringLiteral("QLabel#toast { color: #1b5e20; font-weight: bold; background: transparent; }"));
        m_toast->hide();

        connect(m_quantity, &QSpinBox::valueChanged, this, &OrderWindow::updateTotal);
        connect(apply, &QPushButton::clicked, this, &OrderWindow::applyCoupon);
        connect(m_placeOrder, &QPushButton::clicked, this, &OrderWindow::placeOrder);
        const auto *shortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Return")), this);
        connect(shortcut, &QShortcut::activated, this, &OrderWindow::placeOrder);

        updateTotal();
        statusBar()->showMessage(QStringLiteral("Ready"));
        resize(360, 300);
    }

private:
    /// @brief Recomputes the total from the quantity and discount.
    void updateTotal()
    {
        const double total = m_quantity->value() * 12.50 * (1.0 - m_discount);
        m_total->setText(QStringLiteral("$%1").arg(total, 0, 'f', 2));
    }

    /// @brief Applies the coupon code (only SAVE10 is valid) and shows a confirmation.
    void applyCoupon()
    {
        const QString code = m_coupon->text().trimmed().toUpper();
        if (code != QLatin1StringView("SAVE10")) {
            qCWarning(lcOrder) << "Rejected coupon" << code;
            statusBar()->showMessage(QStringLiteral("Unknown coupon"));
            return;
        }
        m_discount = 0.10;
        updateTotal();
        qCInfo(lcOrder) << "Coupon applied:" << code;

        // Show a confirmation over the action area for a moment.
        m_toast->setText(QStringLiteral("Coupon %1 applied!").arg(code));
        m_toast->setGeometry(m_placeOrder->geometry().adjusted(-8, -8, 8, 8));
        m_toast->raise();
        m_toast->show();
        QTimer::singleShot(1500, m_toast, [this] { m_toast->clear(); });
    }

    /// @brief Places the order (logs it and updates the status bar).
    void placeOrder()
    {
        qCInfo(lcOrder) << "Order placed: quantity" << m_quantity->value() << "total" << m_total->text();
        statusBar()->showMessage(QStringLiteral("Order placed. Thank you!"));
    }

    QSpinBox *m_quantity = nullptr;      ///< Quantity, 1-99.
    QLineEdit *m_coupon = nullptr;       ///< Coupon code entry.
    QLabel *m_total = nullptr;           ///< Order total.
    QPushButton *m_placeOrder = nullptr; ///< The "Place order" button.
    QLabel *m_toast = nullptr;           ///< Transient confirmation message.
    double m_discount = 0.0;             ///< Fraction taken off the total.
};

/// @brief Starts the form, with MCP listeners from the QTMCP_* environment variables.
int main(int argc, char **argv)
{
    const QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("acme-orders"));

    QtMcp::Server mcp;
    QtMcp::installWidgetsIntegration();
    QtMcp::installStandardTools(mcp);
    mcp.listenFromEnvironment();

    OrderWindow window;
    window.show();
    return QApplication::exec();
}
