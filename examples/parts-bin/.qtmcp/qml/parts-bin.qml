// qtmcp-template
// description: Parts Bin's main window, ported to Qt Quick and bound to the live inventory.
// object: inventory = inventory
// written-for: parts-bin
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import "components"

ApplicationWindow {
    id: root
    width: 560; height: 520
    visible: true

    // Fewer than 5 pieces is low on stock: found by trying, since the rule is
    // C++ in the widgets code, not in the inventory. Copied here until it moves
    // there; see notes/examples/widgets-to-qml.md.
    readonly property int reorderLevel: 5

    function money(dollars) { return "$" + dollars.toFixed(2) }

    footer: ToolBar {
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 6
            Label { text: lowStock.count ? "Low on stock:" : "Stock is fine" }
            Repeater {
                id: lowStock
                model: inventory
                delegate: Label {
                    required property string sku
                    required property int quantity
                    visible: quantity < root.reorderLevel
                    text: sku
                }
            }
            Item { Layout.fillWidth: true }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 9

        // A filter of its own: the application's QSortFilterProxyModel belongs
        // to the widgets table, and filtering it would filter that table too.
        TextField {
            id: filter
            Layout.fillWidth: true
            placeholderText: "Filter by SKU or name"
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: inventory
            currentIndex: -1
            headerPositioning: ListView.OverlayHeader
            header: Rectangle {
                z: 2
                width: ListView.view.width
                height: 24
                color: palette.button
                PartColumns {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    sku: "SKU"; name: "Part"; quantity: "Qty"; price: "Unit price"; value: "Value"
                }
            }
            delegate: ItemDelegate {
                id: row
                required property int index
                required property string sku
                required property string name
                required property int quantity
                required property real price
                required property real value
                readonly property bool matches: filter.text === ""
                        || (sku + " " + name).toLowerCase().includes(filter.text.toLowerCase())

                width: ListView.view.width
                visible: matches
                height: matches ? implicitHeight : 0
                highlighted: ListView.isCurrentItem
                onClicked: list.currentIndex = index
                background: Rectangle {
                    color: row.highlighted ? palette.highlight
                            : row.quantity < root.reorderLevel ? "#ffcdd2" : palette.base
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: palette.mid }
                }
                contentItem: PartColumns {
                    sku: row.sku; name: row.name; quantity: row.quantity
                    price: root.money(row.price); value: root.money(row.value)
                }
            }
        }

        RowLayout {
            id: actions
            readonly property string sku: list.currentItem && list.currentItem.visible
                                          ? list.currentItem.sku : ""
            Button { text: "Take one"; enabled: actions.sku !== ""; onClicked: inventory.adjust(actions.sku, -1) }
            Button { text: "Restock +10"; enabled: actions.sku !== ""; onClicked: inventory.adjust(actions.sku, 10) }
            Item { Layout.fillWidth: true }
            Button { text: "Remove"; enabled: actions.sku !== ""; onClicked: inventory.removePart(actions.sku) }
        }

        GroupBox {
            title: "New part"
            Layout.fillWidth: true
            GridLayout {
                anchors.fill: parent
                columns: 2
                Label { text: "SKU:" }
                TextField { id: newSku; Layout.fillWidth: true }
                Label { text: "Name:" }
                TextField { id: newName; Layout.fillWidth: true }
                Label { text: "Quantity:" }
                RowLayout {
                    SpinBox { id: newQuantity; to: 100000; editable: true }
                    Label { text: "at" }
                    SpinBox {
                        id: newPrice // in cents: SpinBox only counts in integers
                        to: 10000000
                        editable: true
                        // The default validator takes digits only, so "0.04" became 4 dollars.
                        validator: RegularExpressionValidator { regularExpression: /\$?\d*(\.\d{0,2})?/ }
                        textFromValue: (v) => root.money(v / 100)
                        valueFromText: (t) => Math.round(parseFloat(t.replace("$", "")) * 100)
                    }
                    Item { Layout.fillWidth: true }
                    Button {
                        text: "Add part"
                        onClicked: {
                            if (inventory.addPart(newSku.text, newName.text, newQuantity.value,
                                                  newPrice.value / 100)) {
                                newSku.clear()
                                newName.clear()
                            }
                        }
                    }
                }
            }
        }

        Label {
            text: inventory.count + " parts, " + inventory.totalQuantity + " pieces, worth "
                  + root.money(inventory.totalValue)
        }
    }
}
