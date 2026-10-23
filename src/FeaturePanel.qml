import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The selected feature: where it is, which way it runs, and its qualifiers.
ColumnLayout {
    id: panel
    spacing: 10
    signal editRequested()

    readonly property var feature: backend.selection

    function formatNumber(value) {
        return translator.language, Number(value).toLocaleString(Qt.locale(), 'f', 0)
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Rectangle {
            width: 14; height: 14
            radius: Math.min(4, theme.radius)
            color: panel.feature.color || "transparent"
        }
        Label {
            Layout.fillWidth: true
            text: panel.feature.label || ""
            font.pixelSize: 18
            font.bold: true
            wrapMode: Text.Wrap
        }
    }
    Label {
        text: panel.feature.type || ""
        color: "#8b919a"
    }

    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: 16
        rowSpacing: 6
        Label { text: qsTr("Start"); color: "#8b919a" }
        Label { text: panel.formatNumber(panel.feature.start || 0) }
        Label { text: qsTr("End"); color: "#8b919a" }
        Label { text: panel.formatNumber(panel.feature.end || 0) }
        Label { text: qsTr("Strand"); color: "#8b919a" }
        Label {
            text: panel.feature.strand > 0 ? qsTr("Forward (+)") : panel.feature.strand < 0 ? qsTr("Reverse (−)") : qsTr("None")
        }
        Label { text: qsTr("Length"); color: "#8b919a" }
        Label { text: qsTr("%1 bp").arg(panel.formatNumber(panel.feature.length || 0)) }
        Label { text: qsTr("Location"); color: "#8b919a" }
        Label {
            Layout.fillWidth: true
            text: panel.feature.location || ""
            font.family: "monospace"
            font.pixelSize: 12
            wrapMode: Text.WrapAnywhere
        }
    }

    Label {
        visible: qualifierList.count > 0
        text: qsTr("Qualifiers")
        color: "#8b919a"
        Layout.topMargin: 6
    }
    ListView {
        id: qualifierList
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 8
        model: panel.feature.qualifiers || []
        ScrollBar.vertical: ScrollBar {}
        delegate: Column {
            width: qualifierList.width - 12
            spacing: 2
            Label {
                text: modelData.key
                font.pixelSize: 12
                color: "#8b919a"
            }
            Label {
                width: parent.width
                text: modelData.value
                wrapMode: Text.Wrap
                maximumLineCount: 6
                elide: Text.ElideRight
            }
        }
    }
    Item { Layout.fillHeight: qualifierList.count === 0 }

    RowLayout {
        Layout.fillWidth: true
        Button {
            text: qsTr("Edit")
            highlighted: true
            Material.foreground: theme.accentForeground
            Material.roundedScale: theme.radius
            onClicked: panel.editRequested()
        }
        Button {
            text: qsTr("Delete")
            flat: true
            Material.roundedScale: theme.radius
            onClicked: backend.removeFeature(backend.selected)
        }
    }
}
