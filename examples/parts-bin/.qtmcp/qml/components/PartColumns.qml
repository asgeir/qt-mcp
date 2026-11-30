import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts

// The parts list's five columns, so the header and the rows line up.
RowLayout {
    id: columns
    property string sku
    property string name
    property string quantity
    property string price
    property string value

    Label { text: columns.sku; Layout.preferredWidth: 80 }
    Label { text: columns.name; Layout.fillWidth: true; elide: Text.ElideRight }
    Label { text: columns.quantity; Layout.preferredWidth: 60; horizontalAlignment: Text.AlignRight }
    Label { text: columns.price; Layout.preferredWidth: 80; horizontalAlignment: Text.AlignRight }
    Label { text: columns.value; Layout.preferredWidth: 80; horizontalAlignment: Text.AlignRight }
}
