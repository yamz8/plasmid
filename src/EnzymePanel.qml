import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Which enzymes the map shows, and how often each cuts.
ColumnLayout {
    id: panel
    spacing: 8

    Label {
        text: qsTr("Restriction enzymes")
        font.pixelSize: 18
        font.bold: true
    }
    Label {
        text: qsTr("%n sites on the map", "", backend.siteCount)
        color: "#8b919a"
    }
    Switch {
        text: qsTr("Single cutters only")
        checked: backend.singleCuttersOnly
        onToggled: backend.singleCuttersOnly = checked
        Layout.leftMargin: -8
    }
    RowLayout {
        Button {
            text: qsTr("All")
            flat: true
            Material.roundedScale: theme.radius
            onClicked: backend.setAllEnzymesEnabled(true)
        }
        Button {
            text: qsTr("None")
            flat: true
            Material.roundedScale: theme.radius
            onClicked: backend.setAllEnzymesEnabled(false)
        }
    }
    ListView {
        id: list
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        model: backend.enzymes
        ScrollBar.vertical: ScrollBar {}
        delegate: ItemDelegate {
            width: list.width - 8
            height: 40
            onClicked: backend.setEnzymeEnabled(modelData.name, !modelData.enabled)
            contentItem: RowLayout {
                spacing: 10
                CheckBox {
                    checked: modelData.enabled
                    onToggled: backend.setEnzymeEnabled(modelData.name, checked)
                    Layout.leftMargin: -10
                }
                Label {
                    text: modelData.name
                    Layout.preferredWidth: 72
                }
                Label {
                    text: modelData.site
                    font.family: "monospace"
                    font.pixelSize: 12
                    color: "#8b919a"
                    Layout.fillWidth: true
                }
                Label {
                    // Enzymes that do not cut, or cut many times, stay off a
                    // single-cutter map; the count says why.
                    text: modelData.count === 0 ? qsTr("none") : qsTr("%n sites", "", modelData.count)
                    color: modelData.count === 1 ? theme.accent : "#8b919a"
                    font.pixelSize: 12
                }
            }
        }
    }
}
