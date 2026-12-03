// Recording a person's input (design 0035, phase 2): sonde/recordStart and sonde/recordStop.
//
// The person is played by Qt's own input entry points, called directly: to Qt that is the
// same as a real mouse and keyboard. The input tools' events, which go through the same
// entry points, must be left out of the recording.

#include "guifixture.h"

#include <QtCore/QJsonArray>
#include <QtGui/QAction>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMenuBar>
#include <QtWidgets/QSpinBox>

// qt_handleMouseEvent and qt_handleKeyEvent are declared by QtTest.

using namespace SondeTest;

namespace {

/// @brief A person at the mouse and keyboard, for the recorder.
class Person
{
public:
    /// @brief Clicks @p w at @p at (its centre by default), as a mouse would.
    void click(QWidget *w, std::optional<QPoint> at = std::nullopt)
    {
        m_time += 1000; // well past the double-click interval: a click of its own
        QWindow *window = w->window()->windowHandle();
        const QPointF pos = w->mapTo(w->window(), at.value_or(w->rect().center()));
        send(window, pos, QEvent::MouseButtonPress);
        send(window, pos, QEvent::MouseButtonRelease);
    }
    /// @brief Clicks @p w twice in quick succession, as a double-click.
    void doubleClick(QWidget *w)
    {
        click(w);
        QWindow *window = w->window()->windowHandle();
        const QPointF pos = w->mapTo(w->window(), w->rect().center());
        send(window, pos, QEvent::MouseButtonPress);
        send(window, pos, QEvent::MouseButtonRelease);
    }
    /// @brief Types @p text into whatever has focus in @p w's window.
    void type(QWidget *w, const QString &text)
    {
        for (const QChar c : text) {
            key(w, QEvent::KeyPress, c.unicode(), Qt::NoModifier, c);
            key(w, QEvent::KeyRelease, c.unicode(), Qt::NoModifier, c);
        }
    }
    /// @brief Presses @p k with @p mods.
    void press(QWidget *w, int k, Qt::KeyboardModifiers mods = Qt::NoModifier)
    {
        key(w, QEvent::KeyPress, k, mods, { });
        key(w, QEvent::KeyRelease, k, mods, { });
    }

private:
    /// @brief Sends one left-button event of @p type at @p pos.
    void send(QWindow *window, const QPointF &pos, QEvent::Type type)
    {
        const Qt::MouseButtons state =
                type == QEvent::MouseButtonPress ? Qt::MouseButtons(Qt::LeftButton) : Qt::NoButton;
        qt_handleMouseEvent(window, pos, window->mapToGlobal(pos), state,
                            type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type,
                            Qt::NoModifier, m_time += 100);
    }
    /// @brief Sends one key event to @p w's window.
    static void key(QWidget *w, QEvent::Type type, int k, Qt::KeyboardModifiers mods,
                    const QString &text)
    {
        qt_handleKeyEvent(w->window()->windowHandle(), type, k, mods, text, false, 1);
    }
    int m_time = 1000; ///< Event timestamps: 100 ms apart, 1 s between clicks.
};

/// @brief A recording's steps, as "call args" lines, for comparing.
QStringList lines(const QJsonObject &recording)
{
    QStringList out;
    for (const auto &s : recording.value(QStringLiteral("steps")).toArray()) {
        const QJsonObject step = s.toObject();
        out << step.value(QStringLiteral("call")).toString() + u' '
                        + QString::fromUtf8(
                                QJsonDocument(step.value(QStringLiteral("args")).toObject())
                                        .toJson(QJsonDocument::Compact));
    }
    return out;
}

} // namespace

/// @brief The widget-only fixture with a recording client.
class RecordingTest : public GuiTest
{
protected:
    bool withQuick() const override { return false; }

    /// @brief Starts recording.
    void start()
    {
        const QJsonObject r = client->request(QStringLiteral("sonde/recordStart"));
        ASSERT_TRUE(r.contains(QStringLiteral("result")))
                << QJsonDocument(r).toJson().toStdString();
    }
    /// @brief Stops recording, and returns the recording.
    QJsonObject stop()
    {
        return client->request(QStringLiteral("sonde/recordStop"))
                .value(QStringLiteral("result"))
                .toObject();
    }
    Person person; ///< At the keyboard.
};

TEST_F(RecordingTest, ClicksAndTypingBecomeSteps)
{
    start();
    person.click(edit);
    person.type(edit, QStringLiteral("SAVE10"));
    person.click(button);
    const QStringList steps = lines(stop());
    EXPECT_EQ(steps,
              (QStringList{ R"(input_click {"object":"#edit"})",
                            R"(input_text {"object":"#edit","text":"SAVE10"})",
                            R"(input_click {"object":"#button"})" }))
            << steps.join(u'\n').toStdString();
    EXPECT_EQ(buttonClicks, 1);
}

TEST_F(RecordingTest, TheToolsInputIsLeftOut)
{
    start();
    call(QStringLiteral("input_click"), { { QStringLiteral("object"), QStringLiteral("button") } });
    call(QStringLiteral("input_text"),
         { { QStringLiteral("object"), QStringLiteral("edit") },
           { QStringLiteral("text"), QStringLiteral("x") } });
    person.click(button);
    EXPECT_EQ(lines(stop()), QStringList{ R"(input_click {"object":"#button"})" });
    EXPECT_EQ(buttonClicks, 2);
}

TEST_F(RecordingTest, KeysAndShortcutsAreInputKeys)
{
    start();
    person.click(edit);
    person.press(edit, Qt::Key_Return);
    person.press(edit, Qt::Key_A, Qt::ControlModifier);
    const QStringList steps = lines(stop());
    ASSERT_EQ(steps.size(), 3) << steps.join(u'\n').toStdString();
    EXPECT_EQ(steps.at(1), R"(input_keys {"keys":"Return","object":"#edit"})");
    EXPECT_EQ(steps.at(2), R"(input_keys {"keys":"Ctrl+A","object":"#edit"})");
}

TEST_F(RecordingTest, APasswordIsNeverRecorded)
{
    edit->setEchoMode(QLineEdit::Password);
    start();
    person.click(edit);
    person.type(edit, QStringLiteral("hunter2"));
    person.click(button);
    const QJsonObject recording = stop();
    const QByteArray all = QJsonDocument(recording).toJson();
    EXPECT_FALSE(all.contains("hunter2"));
    EXPECT_EQ(recording.value(QStringLiteral("secrets")).toArray(),
              QJsonArray{ QStringLiteral("#edit") });
    const QJsonObject typed = recording.value(QStringLiteral("steps")).toArray().at(1).toObject();
    EXPECT_EQ(typed.value(QStringLiteral("secret")).toInt(-1), 0);
}

TEST_F(RecordingTest, AClickAwayFromTheMiddleKeepsItsPlace)
{
    start();
    person.click(slider, QPoint(slider->width() - 3, slider->height() / 2));
    const QStringList steps = lines(stop());
    ASSERT_EQ(steps.size(), 1);
    EXPECT_TRUE(steps.first().startsWith(R"(input_click {"object":"#slider","x":)"))
            << steps.first().toStdString();
}

TEST_F(RecordingTest, ACellIsClickedThroughItsView)
{
    start();
    list->scrollToTop();
    QApplication::processEvents();
    const QRect cell = list->visualItemRect(list->item(2));
    person.click(list->viewport(), cell.center());
    EXPECT_EQ(lines(stop()), QStringList{ R"(cell_click {"object":"#list","row":2})" });
}

TEST_F(RecordingTest, AMenuItemIsItsActionsTrigger)
{
    auto *bar = new QMenuBar(form.get());
    QMenu *fileMenu = bar->addMenu(QStringLiteral("&File"));
    QAction *save = fileMenu->addAction(QStringLiteral("&Save"));
    int saved = 0;
    QObject::connect(save, &QAction::triggered, [&saved] { ++saved; });
    bar->show();
    QApplication::processEvents();
    start();
    // Choosing it in the menu: a press and release on the menu, then the action fires.
    person.click(bar, bar->actionGeometry(fileMenu->menuAction()).center());
    save->trigger(); // what the menu does when its item is released on
    fileMenu->close();
    EXPECT_EQ(lines(stop()),
              QStringList{ R"(object_invoke {"method":"trigger","object":"QAction[text=Save]"})" });
    EXPECT_EQ(saved, 1);
}

TEST_F(RecordingTest, AMenuBuiltWhenItOpensIsHeardToo)
{
    // Its items are made in aboutToShow, after recording started.
    auto *bar = new QMenuBar(form.get());
    QMenu *recent = bar->addMenu(QStringLiteral("&Recent"));
    QAction *notes = nullptr;
    QObject::connect(recent, &QMenu::aboutToShow, [recent, &notes] {
        recent->clear();
        notes = recent->addAction(QStringLiteral("notes.txt"));
        recent->addAction(QStringLiteral("todo.txt"));
    });
    bar->show();
    QApplication::processEvents();
    start();
    person.click(bar, bar->actionGeometry(recent->menuAction()).center());
    ASSERT_NE(notes, nullptr) << "the menu didn't open";
    notes->trigger(); // what the menu does when its item is released on
    recent->close();
    EXPECT_EQ(lines(stop()),
              QStringList{
                      R"(object_invoke {"method":"trigger","object":"QAction[text=notes.txt]"})" });
}

TEST_F(RecordingTest, AnActionFoundTwiceIsRecordedOnce)
{
    // On a menu and a tool bar: one action, found twice when recording starts, and added
    // again while it records.
    auto *bar = new QMenuBar(form.get());
    QMenu *fileMenu = bar->addMenu(QStringLiteral("&File"));
    QAction *save = fileMenu->addAction(QStringLiteral("&Save"));
    form->addAction(save);
    bar->show();
    QApplication::processEvents();
    start();
    bar->addAction(save);
    person.click(bar, bar->actionGeometry(fileMenu->menuAction()).center());
    save->trigger();
    fileMenu->close();
    EXPECT_EQ(lines(stop()),
              QStringList{ R"(object_invoke {"method":"trigger","object":"QAction[text=Save]"})" });
}

TEST_F(RecordingTest, ANewObjectIsWaitedForAndAPauseNoted)
{
    hiddenLabel->hide();
    auto *late = new QPushButton(QStringLiteral("Later"), form.get());
    late->setObjectName(QStringLiteral("late"));
    late->hide();
    QObject::connect(button, &QPushButton::clicked, late,
                     [late] { QTimer::singleShot(50, late, [late] { late->show(); }); });
    start();
    person.click(button);
    QTest::qWait(1100);
    person.click(late);
    const QJsonArray steps = stop().value(QStringLiteral("steps")).toArray();
    ASSERT_EQ(steps.size(), 2);
    const QJsonObject second = steps.at(1).toObject();
    EXPECT_EQ(second.value(QStringLiteral("waitFor")).toString(), QStringLiteral("#late"));
    EXPECT_GE(second.value(QStringLiteral("pauseMs")).toInteger(), 1000);
    EXPECT_FALSE(steps.at(0).toObject().contains(QStringLiteral("waitFor")));
}

TEST_F(RecordingTest, StartingTwiceOrStoppingFirstIsRefused)
{
    EXPECT_TRUE(
            client->request(QStringLiteral("sonde/recordStop")).contains(QStringLiteral("error")));
    start();
    EXPECT_TRUE(
            client->request(QStringLiteral("sonde/recordStart")).contains(QStringLiteral("error")));
    stop();
}

TEST_F(RecordingTest, TheMethodsArentTools)
{
    const QJsonArray tools = client->request(QStringLiteral("tools/list"))
                                     .value(QStringLiteral("result"))
                                     .toObject()
                                     .value(QStringLiteral("tools"))
                                     .toArray();
    // The recorder's own methods (sonde/recordStart, sonde/recordStop) aren't offered as
    // tools; state_record, which records properties, is a tool of its own.
    for (const auto &t : tools) {
        const QString name = t.toObject().value(QStringLiteral("name")).toString();
        EXPECT_FALSE(name.contains(QStringLiteral("recordStart"))
                     || name.contains(QStringLiteral("recordStop"))
                     || name.startsWith(QStringLiteral("sonde/")))
                << name.toStdString();
    }
}

TEST_F(RecordingTest, ADoubleClickIsOneStep)
{
    start();
    person.doubleClick(button);
    EXPECT_EQ(lines(stop()), QStringList{ R"(input_click {"count":2,"object":"#button"})" });
}

TEST_F(RecordingTest, RepeatedKeysAreOneSequence)
{
    start();
    person.click(edit);
    person.press(edit, Qt::Key_Backspace);
    person.press(edit, Qt::Key_Backspace);
    const QStringList steps = lines(stop());
    ASSERT_EQ(steps.size(), 2) << steps.join(u'\n').toStdString();
    EXPECT_EQ(steps.at(1).toStdString(),
              R"(input_keys {"keys":"Backspace, Backspace","object":"#edit"})");
}

TEST_F(RecordingTest, QtsOwnNamesArentUsed)
{
    auto *spin = new QSpinBox(form.get());
    spin->setObjectName(QStringLiteral("spin"));
    spin->setGeometry(200, 400, 80, 30);
    spin->show();
    QApplication::processEvents();
    auto *inner = spin->findChild<QLineEdit *>();
    ASSERT_TRUE(inner);
    ASSERT_EQ(inner->objectName(), QStringLiteral("qt_spinbox_lineedit"));
    start();
    person.click(inner);
    const QStringList steps = lines(stop());
    ASSERT_EQ(steps.size(), 1);
    EXPECT_TRUE(steps.first().startsWith(R"x(input_click {"object":"#spin/QLineEdit")x"))
            << steps.first().toStdString();
}

TEST_F(RecordingTest, TheStepsSoFarCanBeFetched)
{
    start();
    person.click(button);
    const QJsonObject soFar = client->request(QStringLiteral("sonde/recordSteps"))
                                      .value(QStringLiteral("result"))
                                      .toObject();
    EXPECT_EQ(lines(soFar), QStringList{ R"(input_click {"object":"#button"})" });
    person.click(edit);
    EXPECT_EQ(lines(stop()).size(), 2); // still recording after a fetch
}
