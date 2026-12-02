import QtQuick
// The tests' own visualiser for colours: it comes before Sonde's.
Text {
    required property var value
    required property string typeName
    property var previous
    objectName: "testColour"
    text: "test colour " + value
}
