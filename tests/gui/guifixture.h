#pragma once

/// @file guifixture.h
/// @brief Shared fixture for the GUI tests: a server with every tool and
///        integration installed, a Qt Widgets window and a Qt Quick window.

#include <qtmcp/guitools.h>
#include <qtmcp/qmltools.h>
#include <qtmcp/quickintegration.h>
#include <qtmcp/server.h>
#include <qtmcp/widgetsintegration.h>

#include "testsupport.h"

#include <QtGui/QShortcut>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSlider>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QWidget>

#include <gtest/gtest.h>

namespace QtMcpTest {

/// @brief Fixture with a fully equipped server, a widget form and a QML window.
class GuiTest : public ::testing::Test
{
protected:
    /// @brief Installs integrations and tools, builds and shows both windows.
    void SetUp() override
    {
        QtMcp::installWidgetsIntegration();
        QtMcp::installQuickIntegration();
        QtMcp::installStandardTools(server);
        QtMcp::installQmlTools(server); // qml_eval, qml_binding, ui_open_qml, ui_close
        name = uniqueName(QStringLiteral("gui"));
        ASSERT_TRUE(server.listenLocal(name));

        buildForm();
        if (withQuick())
            buildQuick();

        form->activateWindow();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(form.get()));
        (void)QTest::qWaitForWindowActive(form.get(), 1000); // best effort on offscreen

        client = std::make_unique<LocalClient>(name);
        client->initialize();
    }

    /// @brief Destroys the windows (before the server).
    void TearDown() override
    {
        client.reset();
        quick.reset();
        form.reset();
    }

    /// @brief Whether this test needs the QML window (override to skip it).
    virtual bool withQuick() const { return true; }

    /// @brief Calls a tool and returns its result.
    QJsonObject call(const QString &tool, const QJsonObject &args = { })
    {
        return client->callTool(tool, args);
    }
    /// @brief Calls a tool and returns its text.
    QString text(const QString &tool, const QJsonObject &args = { })
    {
        return client->callToolText(tool, args);
    }
    /// @brief Calls a tool and reports whether it returned an error result.
    bool fails(const QString &tool, const QJsonObject &args = { })
    {
        return call(tool, args).value(QStringLiteral("isError")).toBool();
    }

    QtMcp::Server server; ///< Server under test.
    QString name; ///< Local socket name of the server.
    std::unique_ptr<LocalClient> client; ///< Initialized client.

    std::unique_ptr<QWidget> form; ///< The widgets window ("Form Window").
    QLineEdit *edit = nullptr; ///< Line edit "edit" (has focus initially).
    QPushButton *button = nullptr; ///< Push button "button" ("&Press").
    QCheckBox *check = nullptr; ///< Check box "check".
    QSlider *slider = nullptr; ///< Horizontal slider "slider", 0-100.
    QListWidget *list = nullptr; ///< List "list" with 200 items (scrollable).
    QLabel *hiddenLabel = nullptr; ///< Hidden label "hiddenLabel".
    int buttonClicks = 0; ///< Times button was clicked.
    int shortcutHits = 0; ///< Times the Ctrl+K shortcut fired.

    QQmlEngine engine; ///< Engine of the QML window.
    std::unique_ptr<QQuickWindow> quick; ///< The Qt Quick window ("Quick Window").

private:
    /// @brief Builds the Qt Widgets form.
    void buildForm()
    {
        form = std::make_unique<QWidget>();
        form->setObjectName(QStringLiteral("form"));
        form->setWindowTitle(QStringLiteral("Form Window"));
        auto *layout = new QVBoxLayout(form.get());
        edit = new QLineEdit;
        edit->setObjectName(QStringLiteral("edit"));
        button = new QPushButton(QStringLiteral("&Press"));
        button->setObjectName(QStringLiteral("button"));
        QObject::connect(button, &QPushButton::clicked, [this] { ++buttonClicks; });
        check = new QCheckBox(QStringLiteral("Check"));
        check->setObjectName(QStringLiteral("check"));
        slider = new QSlider(Qt::Horizontal);
        slider->setObjectName(QStringLiteral("slider"));
        slider->setRange(0, 100);
        list = new QListWidget;
        list->setObjectName(QStringLiteral("list"));
        for (int i = 0; i < 200; ++i)
            list->addItem(QStringLiteral("item %1").arg(i));
        hiddenLabel = new QLabel(QStringLiteral("secret"));
        hiddenLabel->setObjectName(QStringLiteral("hiddenLabel"));
        hiddenLabel->hide();
        for (QWidget *w :
             std::initializer_list<QWidget *>{ edit, button, check, slider, list, hiddenLabel })
            layout->addWidget(w);
        auto *shortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+K")), form.get());
        shortcut->setContext(Qt::ApplicationShortcut);
        QObject::connect(shortcut, &QShortcut::activated, [this] { ++shortcutHits; });
        form->resize(320, 480);
        form->move(10, 10);
        form->show();
        edit->setFocus();
    }

    /// @brief Builds the Qt Quick window from inline QML.
    void buildQuick()
    {
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            Window {
                objectName: "quickWin"
                title: "Quick Window"
                width: 300; height: 200; x: 400; y: 10
                visible: true
                property int clicks: 0
                Rectangle {
                    objectName: "box"
                    x: 10; y: 10; width: 100; height: 50
                    color: "red"
                    MouseArea { objectName: "boxArea"; anchors.fill: parent; onClicked: clicks++ }
                }
                TextInput { objectName: "input"; x: 10; y: 100; width: 200; height: 30 }
                Rectangle { objectName: "invisible"; visible: false; width: 10; height: 10 }
                Rectangle { objectName: "transparent"; x: 250; y: 150; width: 40; height: 40; opacity: 0 }
            })",
                          QUrl());
        quick.reset(qobject_cast<QQuickWindow *>(component.create()));
        ASSERT_TRUE(quick) << component.errorString().toStdString();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(quick.get()));
    }
};

} // namespace QtMcpTest
