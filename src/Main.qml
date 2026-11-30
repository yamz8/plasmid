import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Plasmid

ApplicationWindow {
    id: win
    width: 1240
    height: 860
    minimumWidth: 760
    minimumHeight: 420
    visible: true
    title: backend.hasSequence ? (backend.dirty ? "• " : "") + backend.name + " — Plasmid" : "Plasmid"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground
    Material.roundedScale: theme.radius

    property bool helpVisible: false
    property bool enzymesVisible: false
    property bool stripVisible: true
    property bool searching: false
    // What to do once unsaved changes are saved or discarded.
    property string pendingAction: ""
    property string pendingDrop: ""
    property bool closeConfirmed: false
    readonly property bool modal: helpVisible || featureDialog.visible || confirmDialog.visible
    // Single-key shortcuts must not fire while a motif is being typed.
    readonly property bool typing: searchField.activeFocus
    readonly property color panelColor: theme.colors.dark_background
    readonly property color lineColor: theme.colors.selection
    readonly property color mutedColor: theme.colors.muted
    // The map keeps at least this much height; the sequence strip shows only
    // in what is left over, and shrinks to its position line otherwise.
    // While searching the strip shows the match, so the map gives up more.
    readonly property int mapMinimumHeight: searching ? 200 : 300
    readonly property int stripHeight: 26 + sequenceStrip.preferredHeight
    readonly property bool stripFits: content.height - header.height - errorBanner.Layout.preferredHeight
                                      - searchBar.Layout.preferredHeight - stripHeight >= mapMinimumHeight

    function formatNumber(value) {
        // Reading the language re-runs bindings when it changes.
        return translator.language, Number(value).toLocaleString(Qt.locale(), 'f', 0)
    }

    function guard(action) {
        if (backend.dirty) {
            pendingAction = action
            confirmDialog.open()
        } else {
            run(action)
        }
    }

    function run(action) {
        if (action === "quit") {
            closeConfirmed = true
            Qt.quit()
        } else if (action === "open") {
            backend.openDialog()
        } else if (action === "drop" && pendingDrop !== "") {
            backend.openFile(pendingDrop)
        }
    }

    function addFeature() {
        if (!backend.hasSequence)
            return
        // A new feature starts under the pointer when it is over the map,
        // and at the cursor otherwise.
        const at = mapView.pointerPosition >= 0 ? mapView.pointerPosition : backend.cursor
        const start = at + 1
        let end = start + Math.min(99, backend.length - 1)
        if (end > backend.length)
            end = backend.circular ? end - backend.length : backend.length
        featureDialog.openFor(-1, {
            "label": "", "type": "misc_feature", "start": start, "end": end, "strand": 1,
            "color": backend.defaultColor("misc_feature")
        })
    }

    function editSelected() {
        if (backend.selected >= 0)
            featureDialog.openFor(backend.selected, backend.selection)
    }

    // Closing the search hands the keys back to the window's shortcuts.
    onSearchingChanged: if (!searching) mapView.forceActiveFocus()

    onClosing: close => {
        if (backend.dirty && !closeConfirmed) {
            close.accepted = false
            guard("quit")
        }
    }

    // On the empty window, 1 to 9 open the recent files listed there.
    Instantiator {
        model: 9
        delegate: Shortcut {
            sequence: String(index + 1)
            context: Qt.ApplicationShortcut
            enabled: !win.modal && !win.typing && !backend.hasSequence && index < backend.recentFiles.length
            onActivated: backend.openRecent(index)
        }
    }
    Shortcut { sequence: "?"; context: Qt.ApplicationShortcut; enabled: !featureDialog.visible && !confirmDialog.visible && !win.typing; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "Q"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing; onActivated: win.guard("quit") }
    Shortcut { sequences: [StandardKey.Open]; context: Qt.ApplicationShortcut; enabled: !win.modal; onActivated: win.guard("open") }
    Shortcut { sequence: "Space"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing && backend.circular; onActivated: backend.linear = !backend.linear }
    Shortcut { sequence: "E"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing && backend.hasSequence; onActivated: win.enzymesVisible = !win.enzymesVisible }
    Shortcut { sequence: "S"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing && backend.hasSequence; onActivated: win.stripVisible = !win.stripVisible }
    Shortcut { sequence: "T"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing && backend.hasSequence; onActivated: backend.setCircular(!backend.circular) }
    Shortcut { sequence: "/"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing && backend.hasSequence; onActivated: { win.searching = true; searchField.forceActiveFocus(); searchField.selectAll() } }
    Shortcut { sequence: "A"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing; onActivated: win.addFeature() }
    Shortcut { sequences: ["Return", "Enter"]; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing && backend.selected >= 0; onActivated: win.editSelected() }
    Shortcut { sequences: ["Delete", "Backspace"]; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing && backend.selected >= 0; onActivated: backend.removeFeature(backend.selected) }
    Shortcut { sequence: "Left"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing && !backend.linear; onActivated: backend.rotate(-5) }
    Shortcut { sequence: "Right"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing && !backend.linear; onActivated: backend.rotate(5) }
    Shortcut { sequence: "Up"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing; onActivated: backend.selectStep(-1) }
    Shortcut { sequence: "Down"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing; onActivated: backend.selectStep(1) }
    Shortcut { sequence: "Shift+Left"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing; onActivated: backend.moveCursor(-1) }
    Shortcut { sequence: "Shift+Right"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing; onActivated: backend.moveCursor(1) }
    Shortcut { sequence: "Ctrl+Left"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing; onActivated: backend.moveCursor(-10) }
    Shortcut { sequence: "Ctrl+Right"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing; onActivated: backend.moveCursor(10) }
    Shortcut { sequence: "Ctrl+Z"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing; onActivated: backend.undo() }
    Shortcut { sequence: "Ctrl+Shift+Z"; context: Qt.ApplicationShortcut; enabled: !win.modal && !win.typing; onActivated: backend.redo() }
    Shortcut { sequence: "Ctrl+S"; context: Qt.ApplicationShortcut; enabled: !win.modal; onActivated: backend.save() }
    Shortcut { sequence: "Ctrl+Shift+S"; context: Qt.ApplicationShortcut; enabled: !win.modal; onActivated: backend.saveAs() }
    Shortcut { sequence: "Ctrl+E"; context: Qt.ApplicationShortcut; enabled: !win.modal; onActivated: backend.exportDialog() }
    Shortcut {
        sequence: "Escape"; context: Qt.ApplicationShortcut; enabled: !featureDialog.visible && !confirmDialog.visible && !win.typing
        onActivated: {
            if (win.helpVisible) win.helpVisible = false
            else if (win.searching) { win.searching = false; backend.clearSearch() }
            else if (win.enzymesVisible) win.enzymesVisible = false
            else backend.select(-1)
        }
    }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        DropArea {
            anchors.fill: parent
            onDropped: drop => {
                if (!drop.hasUrls)
                    return
                win.pendingDrop = drop.urls[0].toString()
                win.guard("drop")
            }
        }

        ColumnLayout {
            id: content
            anchors.fill: parent
            spacing: 0

            // Header: what is open, and the few actions worth a button.
            Rectangle {
                id: header
                Layout.fillWidth: true
                Layout.preferredHeight: 52
                color: win.panelColor
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: win.lineColor }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 8
                    spacing: 6

                    Label {
                        text: backend.hasSequence ? backend.name : qsTr("Plasmid")
                        font.pixelSize: 17
                        font.bold: true
                        elide: Text.ElideRight
                        Layout.maximumWidth: 280
                    }
                    Rectangle {
                        visible: backend.dirty
                        width: 8; height: 8; radius: 4
                        color: theme.accent
                    }
                    Label {
                        visible: backend.hasSequence
                        color: win.mutedColor
                        // The file name only adds something when it isn't
                        // just the sequence's name again.
                        readonly property bool showFile: backend.fileName !== ""
                                                         && backend.fileName.replace(/\.[^.]*$/, "") !== backend.name
                        text: qsTr("%1 bp").arg(win.formatNumber(backend.length)) + "  ·  " +
                              (backend.circular ? qsTr("circular") : qsTr("linear")) +
                              (showFile ? "  ·  " + backend.fileName : "")
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }
                    Item { Layout.fillWidth: !backend.hasSequence }

                    ToolButton {
                        text: qsTr("Open")
                        onClicked: win.guard("open")
                    }
                    ToolButton {
                        visible: backend.hasSequence && backend.circular
                        text: backend.linear ? qsTr("Circular") : qsTr("Linear")
                        onClicked: backend.linear = !backend.linear
                    }
                    ToolButton {
                        visible: backend.hasSequence
                        text: backend.circular ? qsTr("Ring") : qsTr("Line")
                        onClicked: backend.setCircular(!backend.circular)
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Toggle whether the sequence is circular")
                    }
                    ToolButton {
                        visible: backend.hasSequence
                        text: qsTr("Enzymes")
                        checkable: true
                        checked: win.enzymesVisible
                        onClicked: win.enzymesVisible = !win.enzymesVisible
                    }
                    ToolButton {
                        visible: backend.hasSequence
                        text: qsTr("Export")
                        onClicked: backend.exportDialog()
                    }
                    ToolButton {
                        text: "?"
                        onClicked: win.helpVisible = !win.helpVisible
                    }
                }
            }

            // Problems are said in the window, not swallowed.
            Rectangle {
                id: errorBanner
                Layout.fillWidth: true
                visible: backend.error !== ""
                Layout.preferredHeight: visible ? errorText.implicitHeight + 20 : 0
                color: theme.light ? Qt.rgba(theme.colors.red.r, theme.colors.red.g, theme.colors.red.b, 0.16) : "#3a1d1f"
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 8
                    Label {
                        id: errorText
                        text: backend.error
                        color: theme.light ? theme.colors.red : "#ffb4ab"
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                    ToolButton {
                        text: "×"
                        font.pixelSize: 18
                        onClicked: backend.clearError()
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // The map, on white paper as it will be exported.
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    Rectangle {
                        id: paper
                        anchors.fill: parent
                        anchors.margins: 16
                        visible: backend.hasSequence
                        color: "white"
                        radius: theme.radius

                        PlasmidMap {
                            id: mapView
                            anchors.fill: parent
                            anchors.margins: Math.max(8, theme.radius)
                            document: backend
                            accent: theme.accent
                            onActivated: feature => { backend.select(feature); win.editSelected() }

                            // Names the feature under the pointer, which a crowded map may
                            // draw without a label.
                            HoverHandler { id: mapHover }
                            ToolTip {
                                visible: mapView.hovered >= 0 && mapHover.hovered
                                delay: 350
                                text: backend.featureSummary(mapView.hovered)
                                x: mapHover.point.position.x + 14
                                y: mapHover.point.position.y + 18
                            }
                        }
                    }

                    ColumnLayout {
                        anchors.centerIn: parent
                        visible: !backend.hasSequence
                        spacing: 14
                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: qsTr("Open a GenBank, SnapGene or FASTA file to draw its map")
                            font.pixelSize: 18
                        }
                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: qsTr("Or drop one here.")
                            color: win.mutedColor
                        }
                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.topMargin: 6
                            spacing: 8
                            ThemedButton {
                                text: qsTr("Open…")
                                primary: true
                                onClicked: backend.openDialog()
                            }
                            ThemedButton {
                                text: qsTr("Try the pUC19 example")
                                onClicked: backend.openExample()
                            }
                        }
                        Label {
                            visible: backend.recentFiles.length > 0
                            Layout.topMargin: 24
                            Layout.preferredWidth: 460
                            text: qsTr("Recent")
                            color: win.mutedColor
                            font.pixelSize: 12
                        }
                        Repeater {
                            model: backend.recentFiles
                            delegate: ItemDelegate {
                                Layout.preferredWidth: 460
                                Layout.preferredHeight: 40
                                Material.roundedScale: theme.radius
                                onClicked: backend.openRecent(index)
                                contentItem: RowLayout {
                                    spacing: 14
                                    Label {
                                        text: index + 1
                                        font.family: "monospace"
                                        color: theme.accent
                                    }
                                    Label {
                                        text: modelData.name
                                        elide: Text.ElideMiddle
                                        Layout.maximumWidth: 220
                                    }
                                    Label {
                                        text: modelData.folder
                                        color: win.mutedColor
                                        elide: Text.ElideLeft
                                        horizontalAlignment: Text.AlignRight
                                        Layout.fillWidth: true
                                    }
                                }
                            }
                        }
                    }
                }

                // Side panel: the selected feature, or the enzyme list.
                Rectangle {
                    Layout.fillHeight: true
                    Layout.preferredWidth: visible ? 320 : 0
                    visible: backend.hasSequence && (win.enzymesVisible || backend.selected >= 0)
                    color: win.panelColor
                    Rectangle { anchors.left: parent.left; height: parent.height; width: 1; color: win.lineColor }

                    EnzymePanel {
                        anchors.fill: parent
                        anchors.margins: 16
                        visible: win.enzymesVisible
                    }
                    FeaturePanel {
                        anchors.fill: parent
                        anchors.margins: 16
                        visible: !win.enzymesVisible && backend.selected >= 0
                        onEditRequested: win.editSelected()
                    }
                }
            }

            // Search for a motif or primer on both strands.
            Rectangle {
                id: searchBar
                Layout.fillWidth: true
                Layout.preferredHeight: visible ? 76 : 0
                visible: win.searching && backend.hasSequence
                color: win.panelColor
                Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: win.lineColor }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 8
                    anchors.topMargin: 8
                    spacing: 8
                    TextField {
                        id: searchField
                        Layout.fillWidth: true
                        Layout.maximumWidth: 520
                        placeholderText: qsTr("Motif or primer")
                        font.family: "monospace"
                        onTextEdited: backend.search(text)
                        Keys.onReturnPressed: event => backend.nextHit(event.modifiers & Qt.ShiftModifier ? -1 : 1)
                        Keys.onEnterPressed: event => backend.nextHit(event.modifiers & Qt.ShiftModifier ? -1 : 1)
                        Keys.onEscapePressed: { win.searching = false; backend.clearSearch() }
                    }
                    Label {
                        color: win.mutedColor
                        text: backend.motif === "" ? ""
                              : backend.hitCount === 0 ? qsTr("No matches")
                              : qsTr("%1 of %2").arg(backend.currentHit + 1).arg(qsTr("%n matches", "", backend.hitCount))
                    }
                    ToolButton { text: "↑"; enabled: backend.hitCount > 0; onClicked: backend.nextHit(-1) }
                    ToolButton { text: "↓"; enabled: backend.hitCount > 0; onClicked: backend.nextHit(1) }
                    Item { Layout.fillWidth: true }
                    ToolButton { text: "×"; font.pixelSize: 18; onClicked: { win.searching = false; backend.clearSearch() } }
                }
            }

            // Both strands around the cursor.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: visible ? (win.stripFits ? win.stripHeight : 26) : 0
                visible: win.stripVisible && backend.hasSequence
                color: theme.colors.darker_background
                Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: win.lineColor }

                Label {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.leftMargin: 16
                    anchors.topMargin: 8
                    color: win.mutedColor
                    font.pixelSize: 12
                    text: qsTr("Position %1").arg(win.formatNumber(backend.cursor + 1))
                }
                Label {
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.rightMargin: 16
                    anchors.topMargin: 8
                    color: win.mutedColor
                    font.pixelSize: 12
                    text: backend.status !== "" || win.stripFits ? backend.status
                          : qsTr("Make the window taller to see the sequence")
                    elide: Text.ElideLeft
                    width: parent.width / 2
                    horizontalAlignment: Text.AlignRight
                }
                SequenceStrip {
                    id: sequenceStrip
                    visible: win.stripFits
                    anchors.fill: parent
                    anchors.topMargin: 26
                    document: backend
                    accent: theme.accent
                    accentForeground: theme.accentForeground
                    foreground: theme.foreground
                    muted: theme.colors.muted
                    panel: theme.colors.darker_background
                }
            }
        }

        HelpOverlay {
            anchors.fill: parent
            visible: win.helpVisible
            onDismissed: win.helpVisible = false
        }
    }

    FeatureDialog {
        id: featureDialog
        anchors.centerIn: parent
    }

    Dialog {
        id: confirmDialog
        anchors.centerIn: parent
        modal: true
        title: qsTr("Save changes to %1?").arg(backend.name)
        Material.roundedScale: theme.radius

        Label {
            text: qsTr("Your edits will be lost if you don't save them.")
            wrapMode: Text.Wrap
            width: 360
        }

        footer: DialogButtonBox {
            LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
            LayoutMirroring.childrenInherit: true
            ThemedButton {
                text: qsTr("Discard")
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
            }
            ThemedButton {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            ThemedButton {
                text: qsTr("Save")
                primary: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            onDiscarded: { confirmDialog.close(); win.run(win.pendingAction) }
        }
        onAccepted: {
            // Saving may ask for a file name first; the action runs once
            // the changes are on disk.
            win.saveThen = win.pendingAction
            backend.save()
        }
    }

    property string saveThen: ""
    Connections {
        target: backend
        function onHistoryChanged() {
            if (!backend.dirty && win.saveThen !== "") {
                const action = win.saveThen
                win.saveThen = ""
                win.run(action)
            }
        }
        function onDialogCancelled() { win.saveThen = "" }
        function onErrorChanged() { if (backend.error !== "") win.saveThen = "" }
    }
}
