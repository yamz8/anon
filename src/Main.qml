import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1180
    height: 760
    minimumWidth: 900
    minimumHeight: 480
    visible: true
    title: "Anon"
    color: "#0e0e10"

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    readonly property color surface: "#16161a"
    readonly property color lineColor: "#26262c"
    readonly property color textColor: "#e6e6ea"
    readonly property color dim: "#8b8b94"
    readonly property color danger: "#ef6461"
    readonly property color hashColor: "#6cb6ff"
    readonly property color warn: "#f0a35e"

    property bool helpVisible: false
    property bool showDiff: false
    property int selectedRow: 0
    property int selectedDiff: 0
    property bool forceQuit: false
    readonly property bool dialogOpen: editDialog.visible || quitDialog.visible
    readonly property bool keysEnabled: !dialogOpen && !backend.busy
    readonly property int currentRow: showDiff ? (backend.diffRows.length ? backend.diffRows[Math.min(selectedDiff, backend.diffRows.length - 1)].index : -1)
                                               : (backend.rows.length ? Math.min(selectedRow, backend.rows.length - 1) : -1)
    readonly property var current: currentRow >= 0 ? backend.rows[currentRow] : null

    function actionColor(action) {
        return action === "remove" ? danger : action === "replace" ? theme.accent : action === "hash" ? hashColor : dim
    }
    function actionLabel(action) {
        return action === "remove" ? qsTr("Remove") : action === "replace" ? qsTr("Replace")
             : action === "hash" ? qsTr("Hash") : qsTr("Keep")
    }
    function requestQuit() {
        if (backend.unexported)
            quitDialog.open()
        else
            Qt.quit()
    }
    function moveSelection(delta) {
        const list = showDiff ? diffList : table
        const count = showDiff ? backend.diffRows.length : backend.rows.length
        if (!count)
            return
        const next = Math.max(0, Math.min(count - 1, (showDiff ? selectedDiff : selectedRow) + delta))
        if (showDiff) selectedDiff = next; else selectedRow = next
        list.positionViewAtIndex(next, ListView.Contain)
    }
    function setAction(action) {
        if (current && !current.locked)
            backend.setAction(currentRow, action)
    }
    function editCurrent() {
        if (!current || current.locked)
            return
        editField.text = current.action === "replace" ? current.value : ""
        editDialog.open()
    }

    onClosing: (close) => {
        if (backend.unexported && !forceQuit) {
            close.accepted = false
            quitDialog.open()
        }
    }

    Shortcut { sequences: ["?", "Shift+?"]; context: Qt.ApplicationShortcut; enabled: !win.dialogOpen; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "Escape"; context: Qt.ApplicationShortcut; enabled: win.helpVisible; onActivated: win.helpVisible = false }
    Shortcut { sequence: "Q"; context: Qt.ApplicationShortcut; enabled: !win.dialogOpen; onActivated: win.requestQuit() }
    Shortcut { sequence: "Space"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: backend.anonymize() }
    Shortcut { sequence: "Tab"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: win.showDiff = !win.showDiff }
    Shortcut { sequence: "K"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: win.setAction("keep") }
    Shortcut { sequence: "R"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: win.setAction("replace") }
    Shortcut { sequence: "H"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: win.setAction("hash") }
    Shortcut { sequences: ["X", "Delete"]; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: win.setAction("remove") }
    Shortcut { sequences: ["E", "Return", "Enter"]; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: win.editCurrent() }
    Shortcut { sequence: "Backspace"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled && !!win.current; onActivated: backend.resetTag(win.currentRow) }
    Shortcut { sequences: [StandardKey.Undo]; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: backend.undo() }
    Shortcut { sequences: ["Ctrl+Shift+Z", StandardKey.Redo]; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: backend.redo() }
    Shortcut { sequence: "Up"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: win.moveSelection(-1) }
    Shortcut { sequence: "Down"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: win.moveSelection(1) }
    Shortcut { sequence: "PgUp"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: win.moveSelection(-15) }
    Shortcut { sequence: "PgDown"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: win.moveSelection(15) }
    Shortcut { sequence: "Home"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: win.moveSelection(-100000) }
    Shortcut { sequence: "End"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: win.moveSelection(100000) }
    Shortcut { sequence: "["; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: backend.currentFile = backend.currentFile - 1 }
    Shortcut { sequence: "]"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: backend.currentFile = backend.currentFile + 1 }
    Shortcut {
        sequence: "D"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled
        onActivated: backend.dateMode = backend.dateMode === "clean" ? "shift" : backend.dateMode === "shift" ? "keep" : "clean"
    }
    Shortcut { sequence: "U"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: backend.remapUids = !backend.remapUids }
    Shortcut { sequence: "P"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: backend.removePrivate = !backend.removePrivate }
    Shortcut { sequence: "Ctrl+O"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: backend.openFile() }
    Shortcut { sequence: "Ctrl+Shift+O"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: backend.openFolder() }
    Shortcut { sequence: "Ctrl+L"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: backend.openProfile() }
    Shortcut { sequence: "Ctrl+S"; context: Qt.ApplicationShortcut; enabled: win.keysEnabled; onActivated: backend.saveProfile() }

    Connections {
        target: backend
        function onFilesChanged() { win.selectedRow = 0; win.selectedDiff = 0 }
    }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 56
                color: win.surface

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 12
                    spacing: 6

                    Label {
                        text: "anon"
                        font.pixelSize: 18
                        font.bold: true
                        color: win.textColor
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.leftMargin: 10
                        text: backend.inputPath || qsTr("Remove patient details from DICOM files before sharing them")
                        color: win.dim
                        elide: Text.ElideMiddle
                    }
                    Button {
                        Material.roundedScale: theme.radius
                        flat: true
                        focusPolicy: Qt.NoFocus
                        text: qsTr("Open File")
                        enabled: !backend.busy
                        onClicked: backend.openFile()
                    }
                    Button {
                        Material.roundedScale: theme.radius
                        flat: true
                        focusPolicy: Qt.NoFocus
                        text: qsTr("Open Folder")
                        enabled: !backend.busy
                        onClicked: backend.openFolder()
                    }
                    Button {
                        Material.roundedScale: theme.radius
                        id: profileButton
                        flat: true
                        focusPolicy: Qt.NoFocus
                        text: qsTr("Profile")
                        enabled: !backend.busy
                        onClicked: profileMenu.open()

                        Menu {
                            id: profileMenu
                            y: profileButton.height
                            Material.roundedScale: theme.radius
                            MenuItem { text: qsTr("Load Profile…"); onTriggered: backend.openProfile() }
                            MenuItem { text: qsTr("Save Profile…"); onTriggered: backend.saveProfile() }
                        }
                    }
                    Button {
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        Material.background: theme.accent
                        Material.foreground: theme.accentForeground
                        text: qsTr("Anonymize")
                        enabled: backend.files.length > 0 && !backend.busy
                        onClicked: backend.anonymize()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 52
                color: win.color

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 14

                    Label { text: qsTr("Dates"); color: win.dim }
                    ComboBox {
                        id: dateBox
                        focusPolicy: Qt.NoFocus
                        Layout.preferredWidth: 220
                        textRole: "text"
                        valueRole: "key"
                        model: [
                            { key: "clean", text: qsTr("Remove (profile)") },
                            { key: "shift", text: qsTr("Shift per patient") },
                            { key: "keep", text: qsTr("Keep") }
                        ]
                        Layout.preferredHeight: 44
                        // indexOfValue() runs before the model is built, so look it up directly.
                        currentIndex: ["clean", "shift", "keep"].indexOf(backend.dateMode)
                        onActivated: backend.dateMode = currentValue
                    }
                    Switch {
                        focusPolicy: Qt.NoFocus
                        text: qsTr("Remap UIDs")
                        checked: backend.remapUids
                        onToggled: backend.remapUids = checked
                    }
                    Switch {
                        focusPolicy: Qt.NoFocus
                        text: qsTr("Remove private tags")
                        checked: backend.removePrivate
                        onToggled: backend.removePrivate = checked
                    }
                    Item { Layout.fillWidth: true }
                    TabBar {
                        id: viewTabs
                        focusPolicy: Qt.NoFocus
                        currentIndex: win.showDiff ? 1 : 0
                        background: Item {}
                        TabButton {
                            focusPolicy: Qt.NoFocus
                            width: implicitWidth
                            text: qsTr("Tags")
                            onClicked: win.showDiff = false
                        }
                        TabButton {
                            focusPolicy: Qt.NoFocus
                            width: implicitWidth
                            text: qsTr("Diff")
                            onClicked: win.showDiff = true
                        }
                    }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: win.lineColor }
            }

            NoticeBar {
                Layout.fillWidth: true
                visible: backend.burnedIn !== ""
                tint: win.warn
                text: qsTr("Pixels may show patient details. %1 anon only edits tags, so this file is not confirmed clean: inspect the images before sharing them.").arg(backend.burnedIn)
            }
            NoticeBar {
                Layout.fillWidth: true
                visible: backend.fileError !== ""
                tint: win.danger
                text: qsTr("This file can't be anonymized: %1").arg(backend.fileError)
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                Rectangle {
                    Layout.preferredWidth: Math.min(250, win.width * 0.2)
                    Layout.fillHeight: true
                    visible: backend.files.length > 1
                    color: win.surface

                    ListView {
                        id: fileList
                        anchors.fill: parent
                        clip: true
                        model: backend.files
                        currentIndex: backend.currentFile
                        ScrollBar.vertical: ScrollBar {}
                        delegate: ItemDelegate {
                            required property var modelData
                            required property int index
                            width: ListView.view.width
                            height: 34
                            focusPolicy: Qt.NoFocus
                            highlighted: index === backend.currentFile
                            onClicked: backend.currentFile = index
                            contentItem: RowLayout {
                                spacing: 8
                                Rectangle {
                                    Layout.preferredWidth: 8
                                    Layout.preferredHeight: 8
                                    radius: 4
                                    color: modelData.error ? win.danger : modelData.risk ? win.warn : "transparent"
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.name
                                    elide: Text.ElideMiddle
                                    color: modelData.error ? win.danger : win.textColor
                                }
                            }
                        }
                    }
                    Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: win.lineColor }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 0

                    TagRow {
                        Layout.fillWidth: true
                        header: true
                        visible: backend.rows.length > 0 && !win.showDiff
                    }

                    StackLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        currentIndex: win.showDiff ? 1 : 0

                        ListView {
                            id: table
                            clip: true
                            model: backend.rows
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.vertical: ScrollBar {}
                            delegate: TagRow {
                                required property var modelData
                                required property int index
                                width: ListView.view.width
                                row: modelData
                                striped: index % 2 === 1
                                selected: index === win.currentRow
                                onPicked: win.selectedRow = index
                                onEdit: { win.selectedRow = index; win.editCurrent() }
                            }
                        }

                        ListView {
                            id: diffList
                            clip: true
                            model: backend.diffRows
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.vertical: ScrollBar {}
                            delegate: DiffRow {
                                required property var modelData
                                required property int index
                                width: ListView.view.width
                                row: modelData
                                selected: index === win.selectedDiff
                                onPicked: win.selectedDiff = index
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: detail.implicitHeight + 16
                visible: win.current !== null
                color: win.surface

                Label {
                    id: detail
                    anchors.fill: parent
                    anchors.margins: 8
                    anchors.leftMargin: 16
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    color: win.textColor
                    textFormat: Text.PlainText
                    text: win.current
                          ? qsTr("%1 %2 (%3) · %4 · %5").arg(win.current.tag).arg(win.current.name).arg(win.current.vr)
                                .arg(win.actionLabel(win.current.action)).arg(win.current.reason || qsTr("Not in the profile"))
                          : ""
                }
                Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: win.lineColor }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 36
                color: win.surface

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 16

                    Label {
                        visible: backend.rows.length > 0
                        text: qsTr("%n tags will change", "", backend.changeCount)
                        color: theme.accent
                        font.bold: true
                    }
                    ProgressBar {
                        visible: backend.busy
                        Layout.preferredWidth: 160
                        indeterminate: backend.progress === 0
                        value: backend.progress
                    }
                    Label {
                        Layout.fillWidth: true
                        text: backend.status
                        color: backend.statusIsError ? win.warn : win.dim
                        elide: Text.ElideRight
                    }
                    Label {
                        text: qsTr("? Shortcuts")
                        color: win.dim
                    }
                }
                Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: win.lineColor }
            }
        }

        ColumnLayout {
            anchors.centerIn: parent
            visible: backend.files.length === 0
            spacing: 14
            width: Math.min(parent.width - 64, 520)

            Label {
                Layout.alignment: Qt.AlignHCenter
                text: backend.busy ? qsTr("Reading…") : qsTr("Open a DICOM file or folder")
                font.pixelSize: 22
                color: win.textColor
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: win.dim
                text: qsTr("anon writes anonymized copies to a separate folder and never changes the originals. It is not a certified de-identification tool: check the output before you share it.")
            }
            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 10
                Button {
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    text: qsTr("Open File")
                    enabled: !backend.busy
                    onClicked: backend.openFile()
                }
                Button {
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    Material.background: theme.accent
                    Material.foreground: theme.accentForeground
                    text: qsTr("Open Folder")
                    enabled: !backend.busy
                    onClicked: backend.openFolder()
                }
            }
        }

        KeyHelp {
            anchors.fill: parent
            visible: win.helpVisible
            onDismissed: win.helpVisible = false
        }
    }

    Dialog {
        id: editDialog
        anchors.centerIn: Overlay.overlay
        width: Math.min(win.width - 64, 460)
        modal: true
        Material.roundedScale: theme.radius
        // A dark scrim; Material's own dims a dark window towards grey.
        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.6) }
        title: win.current ? qsTr("Replace %1").arg(win.current.name) : ""
        onOpened: { editField.forceActiveFocus(); editField.selectAll() }
        onAccepted: backend.setReplacement(win.currentRow, editField.text)

        TextField {
            id: editField
            Material.roundedScale: theme.radius
            width: parent.width
            placeholderText: qsTr("New value (empty to clear it)")
            onAccepted: editDialog.accept()
        }

        footer: DialogButtonBox {
            Button { Material.roundedScale: theme.radius; text: qsTr("Cancel"); flat: true; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
            Button { Material.roundedScale: theme.radius; text: qsTr("Replace"); flat: true; DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole }
        }
    }

    Dialog {
        id: quitDialog
        anchors.centerIn: Overlay.overlay
        width: Math.min(win.width - 64, 460)
        modal: true
        Material.roundedScale: theme.radius
        // A dark scrim; Material's own dims a dark window towards grey.
        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.6) }
        title: qsTr("Quit without anonymizing?")
        onAccepted: { win.forceQuit = true; Qt.quit() }

        Label {
            width: parent.width
            wrapMode: Text.WordWrap
            text: qsTr("The open files haven't been anonymized with these settings yet.")
        }

        footer: DialogButtonBox {
            Button { Material.roundedScale: theme.radius; text: qsTr("Cancel"); flat: true; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
            Button { Material.roundedScale: theme.radius; text: qsTr("Quit"); flat: true; DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole }
        }
    }
}
