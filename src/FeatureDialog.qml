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
    property int originalStart: 0
    property int originalEnd: 0
    property bool multipart: false
    readonly property var swatches: ["#4a7fc1", "#6a9fd8", "#3f9b5a", "#c4473d", "#d9a326", "#8a5cc2",
                                     "#2f9c9c", "#e07b39", "#d6609a", "#8c8f96"]

    function openFor(featureIndex, values) {
        index = featureIndex
        originalStart = values.start
        originalEnd = values.end
        multipart = String(values.location || "").indexOf("join(") >= 0 || String(values.location || "").indexOf("order(") >= 0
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
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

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
                // A color from the file, even one that is not in the swatches, stays.
                if (dialog.color === backend.defaultColor(dialog.previousType))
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
            color: theme.colors.muted
            font.pixelSize: 12
        }
        Label {
            visible: dialog.multipart && (parseInt(startField.text) !== dialog.originalStart
                                          || parseInt(endField.text) !== dialog.originalEnd)
            text: qsTr("Changing the ends replaces this feature's parts with one range")
            wrapMode: Text.Wrap
            color: theme.colors.muted
            font.pixelSize: 12
            Layout.fillWidth: true
        }
        RowLayout {
            spacing: 4
            Repeater {
                model: [{ "value": 1, "text": qsTr("Forward") }, { "value": -1, "text": qsTr("Reverse") },
                        { "value": 0, "text": qsTr("None") }]
                delegate: ThemedButton {
                    text: modelData.text
                    primary: dialog.strand === modelData.value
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
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true
        ThemedButton {
            text: qsTr("Cancel")
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
        ThemedButton {
            text: dialog.index < 0 ? qsTr("Add") : qsTr("Save")
            primary: true
            DialogButtonBox.buttonRole: DialogButtonBox.ApplyRole
            onClicked: dialog.apply()
        }
        onRejected: dialog.close()
    }
}
