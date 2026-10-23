import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Adds a feature, or edits one: label, type, where it runs, and its color.
Dialog {
    id: dialog
    modal: true
    width: 460
    Material.roundedScale: theme.radius
    title: index < 0 ? qsTr("Add feature") : qsTr("Edit feature")

    property int index: -1
    property int strand: 1
    property string color: ""
    readonly property var swatches: ["#4a7fc1", "#6a9fd8", "#3f9b5a", "#c4473d", "#d9a326", "#8a5cc2",
                                     "#2f9c9c", "#e07b39", "#d6609a", "#8c8f96"]

    function openFor(featureIndex, values) {
        index = featureIndex
        labelField.text = values.label || ""
        const types = backend.featureTypes
        const type = values.type || "misc_feature"
        typeBox.model = types.indexOf(type) < 0 ? types.concat([type]) : types
        typeBox.currentIndex = typeBox.model.indexOf(type)
        startField.text = values.start
        endField.text = values.end
        strand = values.strand
        color = values.color || backend.defaultColor(type)
        open()
        labelField.forceActiveFocus()
        labelField.selectAll()
    }

    function apply() {
        const values = {
            "label": labelField.text,
            "type": typeBox.currentText,
            "start": parseInt(startField.text),
            "end": parseInt(endField.text),
            "strand": strand,
            "color": color
        }
        const ok = index < 0 ? backend.addFeature(values) >= 0 : backend.updateFeature(index, values)
        if (ok)
            close()
    }

    ColumnLayout {
        width: parent.width
        spacing: 12

        TextField {
            id: labelField
            Layout.fillWidth: true
            placeholderText: qsTr("Label")
            onAccepted: dialog.apply()
        }
        ComboBox {
            id: typeBox
            Layout.fillWidth: true
            onActivated: {
                // A color that was only the old type's default follows the type.
                if (dialog.swatches.indexOf(dialog.color) < 0 || dialog.color === backend.defaultColor(dialog.previousType))
                    dialog.color = backend.defaultColor(currentText)
                dialog.previousType = currentText
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            TextField {
                id: startField
                Layout.fillWidth: true
                placeholderText: qsTr("Start")
                inputMethodHints: Qt.ImhDigitsOnly
                validator: IntValidator { bottom: 1; top: Math.max(1, backend.length) }
                onAccepted: dialog.apply()
            }
            TextField {
                id: endField
                Layout.fillWidth: true
                placeholderText: qsTr("End")
                inputMethodHints: Qt.ImhDigitsOnly
                validator: IntValidator { bottom: 1; top: Math.max(1, backend.length) }
                onAccepted: dialog.apply()
            }
        }
        Label {
            visible: backend.circular && parseInt(startField.text) > parseInt(endField.text)
            text: qsTr("Runs across the origin")
            color: "#8b919a"
            font.pixelSize: 12
        }
        RowLayout {
            spacing: 4
            Repeater {
                model: [{ "value": 1, "text": qsTr("Forward") }, { "value": -1, "text": qsTr("Reverse") },
                        { "value": 0, "text": qsTr("None") }]
                delegate: Button {
                    text: modelData.text
                    checkable: true
                    checked: dialog.strand === modelData.value
                    flat: !checked
                    highlighted: checked
                    Material.foreground: checked ? theme.accentForeground : undefined
                    Material.roundedScale: theme.radius
                    onClicked: dialog.strand = modelData.value
                }
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 8
            Repeater {
                model: dialog.swatches
                delegate: Rectangle {
                    width: 28; height: 28
                    radius: Math.min(4, theme.radius)
                    color: modelData
                    border.width: dialog.color === modelData ? 3 : 0
                    border.color: theme.accent
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: dialog.color = modelData
                    }
                }
            }
        }
    }

    property string previousType: ""
    onOpened: previousType = typeBox.currentText

    footer: DialogButtonBox {
        Button {
            text: qsTr("Cancel")
            flat: true
            Material.roundedScale: theme.radius
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
        Button {
            text: dialog.index < 0 ? qsTr("Add") : qsTr("Save")
            Material.background: theme.accent
            Material.foreground: theme.accentForeground
            Material.roundedScale: theme.radius
            DialogButtonBox.buttonRole: DialogButtonBox.ApplyRole
            onClicked: dialog.apply()
        }
        onRejected: dialog.close()
    }
}
