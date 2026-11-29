import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window
    objectName: "mainWindow"
    title: "QtMcp Quick Demo"
    width: 400
    height: 360
    visible: true

    property int count: 0

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        TextField {
            id: nameField
            objectName: "nameField"
            placeholderText: "Your name"
            Layout.fillWidth: true
            onAccepted: greetButton.clicked()
        }

        Switch {
            id: shout
            objectName: "shoutSwitch"
            text: "Shout"
        }

        Slider {
            objectName: "volumeSlider"
            from: 0; to: 100
            Layout.fillWidth: true
            onMoved: if (value > 90) console.warn("Volume dangerously high:", Math.round(value))
        }

        Button {
            id: greetButton
            objectName: "greetButton"
            text: "Greet"
            onClicked: {
                let text = "Hello, " + (nameField.text.length ? nameField.text : "world") + "!"
                if (shout.checked)
                    text = text.toUpperCase()
                greeting.text = text
                window.count++
                console.info("Greeted", nameField.text, "count", window.count)
            }
        }

        Label {
            id: greeting
            objectName: "greetingLabel"
            text: "Nobody greeted yet."
            font.pixelSize: 20
        }

        Item { Layout.fillHeight: true }
    }
}
