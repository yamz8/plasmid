import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Which enzymes the map shows, and how often each cuts. Those that cut come
// first; the rest are dimmed below them.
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
        color: theme.colors.muted
    }
    Switch {
        text: qsTr("Single cutters only")
        checked: backend.singleCuttersOnly
        onToggled: backend.singleCuttersOnly = checked
        Layout.leftMargin: -8
    }
    RowLayout {
        Layout.leftMargin: -8
        ThemedButton {
            text: qsTr("All")
            onClicked: backend.setAllEnzymesEnabled(true)
        }
        ThemedButton {
            text: qsTr("None")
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
        section.property: "group"
        section.delegate: Label {
            required property string section
            width: list.width - 8
            topPadding: 10
            bottomPadding: 2
            text: section
            color: theme.colors.muted
            font.pixelSize: 12
        }
        delegate: ItemDelegate {
            width: list.width - 8
            height: 32
            leftPadding: 0
            // An enzyme that doesn't cut changes nothing on the map.
            opacity: modelData.count === 0 ? 0.5 : 1
            onClicked: backend.setEnzymeEnabled(modelData.name, !modelData.enabled)
            contentItem: RowLayout {
                spacing: 6
                CheckBox {
                    checked: modelData.enabled
                    onToggled: backend.setEnzymeEnabled(modelData.name, checked)
                    padding: 0
                    Layout.preferredWidth: 32
                }
                Label {
                    text: modelData.name
                    Layout.preferredWidth: 72
                }
                Label {
                    text: modelData.site
                    font.family: "monospace"
                    font.pixelSize: 12
                    color: theme.colors.muted
                    Layout.fillWidth: true
                }
                Label {
                    // Enzymes that cut many times stay off a single-cutter
                    // map; the count says why.
                    visible: modelData.count > 0
                    text: qsTr("%n sites", "", modelData.count)
                    color: modelData.count === 1 ? theme.accent : theme.colors.muted
                    font.pixelSize: 12
                }
            }
        }
    }
}
