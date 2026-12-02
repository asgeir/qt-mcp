// sonde-template
// description: A model as a live table: its rows and columns, with the roles chosen in each cell, values drawn by type.
// object: model = QAbstractItemView
// param: roles = ["display"]  the roles to show in each cell, such as display, toolTip, checkState or a model's own
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import "components"

ApplicationWindow {
    id: root

    // The model: objects.model itself, or the model of the view it is.
    readonly property var model: sonde.objects.model ? sonde.model(sonde.objects.model) : null
    // For an agent (object_inspect on the window) and the tests.
    readonly property int rows: table.rows
    readonly property int columns: table.columns

    width: 640
    height: 420
    title: "Model: " + (sonde.objects.model ? sonde.objects.model.objectName
                                                || sonde.describe(sonde.objects.model).className
                                            : "nothing")

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 6
        spacing: 4

        Label {
            Layout.fillWidth: true
            visible: !root.model
            color: "#e57373"
            wrapMode: Text.Wrap
            text: "No model: pass objects.model, a model or a view that has one"
        }

        Label {
            Layout.fillWidth: true
            visible: !!root.model
            color: "#757575"
            text: table.rows + " row(s), " + table.columns + " column(s); roles: "
                  + sonde.params.roles.join(", ")
        }

        HorizontalHeaderView {
            Layout.fillWidth: true
            syncView: table
            clip: true
        }

        TableView {
            id: table
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: root.model
            columnSpacing: 1
            rowSpacing: 1
            columnWidthProvider: column => Math.max(80, (width - columns) / Math.max(1, columns))

            delegate: Rectangle {
                id: cell

                required property var model
                required property int row

                implicitHeight: Math.max(24, roleColumn.implicitHeight + 4)
                color: row % 2 ? "#f5f5f5" : "#ffffff"

                Column {
                    id: roleColumn
                    anchors.fill: parent
                    anchors.margins: 2
                    Repeater {
                        model: sonde.params.roles
                        delegate: ValueCell {
                            required property string modelData
                            width: roleColumn.width
                            info: sonde.describeValue(cell.model[modelData])
                        }
                    }
                }
            }
        }
    }
}
