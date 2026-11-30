import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Every shortcut, on ?.
Rectangle {
    id: overlay
    color: theme.light ? "#ccf4f1ea" : "#cc0e0e10"
    signal dismissed()

    MouseArea {
        anchors.fill: parent
        onClicked: overlay.dismissed()
    }

    readonly property var shortcuts: [
        ["Ctrl+O", qsTr("Open a GenBank, SnapGene or FASTA file")],
        ["1 … 9", qsTr("Open a recent file, before one is open")],
        ["Space", qsTr("Switch between circular and linear view")],
        ["T", qsTr("Toggle whether the sequence is circular")],
        ["E", qsTr("Show or hide the enzyme list")],
        ["/", qsTr("Search for a motif or primer")],
        ["Enter / Shift+Enter", qsTr("Next or previous match while searching")],
        ["← →", qsTr("Rotate the map")],
        ["↑ ↓", qsTr("Select the previous or next feature")],
        ["Shift+← →", qsTr("Move the cursor one base")],
        ["Ctrl+← →", qsTr("Move the cursor ten bases")],
        ["A", qsTr("Add a feature under the pointer or at the cursor")],
        ["Enter", qsTr("Edit the selected feature")],
        ["Delete", qsTr("Delete the selected feature")],
        ["S", qsTr("Show or hide the sequence strip")],
        ["Ctrl+Z", qsTr("Undo")],
        ["Ctrl+Shift+Z", qsTr("Redo")],
        ["Ctrl+S", qsTr("Save as GenBank")],
        ["Ctrl+Shift+S", qsTr("Save as a new file")],
        ["Ctrl+E", qsTr("Export the map as SVG or PNG")],
        ["Esc", qsTr("Clear the selection or close the search")],
        ["?", qsTr("Show this list")],
        ["Q", qsTr("Quit")]
    ]

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, grid.implicitWidth + 64)
        height: Math.min(parent.height - 48, column.implicitHeight + 48)
        radius: theme.radius
        color: theme.colors.dark_background
        border.color: theme.colors.selection

        Column {
            id: column
            anchors.fill: parent
            anchors.margins: 24
            spacing: 16
            Label {
                text: qsTr("Keyboard shortcuts")
                font.pixelSize: 18
                font.bold: true
            }
            GridLayout {
                id: grid
                columns: 2
                columnSpacing: 24
                rowSpacing: 7
                Repeater {
                    model: overlay.shortcuts.length * 2
                    delegate: Label {
                        readonly property var entry: overlay.shortcuts[Math.floor(index / 2)]
                        text: index % 2 === 0 ? entry[0] : entry[1]
                        color: index % 2 === 0 ? theme.accent : theme.foreground
                        font.family: index % 2 === 0 ? "monospace" : Qt.application.font.family
                    }
                }
            }
        }
    }
}
