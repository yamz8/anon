import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Every shortcut, shown with ?.
Rectangle {
    id: root
    signal dismissed()
    color: Qt.rgba(0, 0, 0, 0.72)

    readonly property var keys: [
        ["Space", qsTr("Anonymize: choose an output folder and an audit file")],
        ["Tab", qsTr("Switch between the tag table and the diff")],
        ["↑ ↓", qsTr("Select a tag")],
        ["K", qsTr("Keep the selected tag")],
        ["R", qsTr("Replace it (empty, or the profile's dummy value)")],
        ["E / Enter", qsTr("Replace it with text you type")],
        ["H", qsTr("Hash it into a consistent pseudonym or UID")],
        ["X / Delete", qsTr("Remove it")],
        ["Backspace", qsTr("Return it to the profile's action")],
        ["D", qsTr("Cycle dates: remove, shift, keep")],
        ["U", qsTr("Toggle UID remapping")],
        ["P", qsTr("Toggle removing private tags")],
        ["[ ]", qsTr("Previous or next file")],
        ["Ctrl+O", qsTr("Open a file")],
        ["Ctrl+Shift+O", qsTr("Open a folder")],
        ["Ctrl+L / Ctrl+S", qsTr("Load or save a profile")],
        ["Ctrl+Z / Ctrl+Shift+Z", qsTr("Undo or redo")],
        ["?", qsTr("Show or hide these shortcuts")],
        ["Q", qsTr("Quit")]
    ]

    TapHandler { onTapped: root.dismissed() }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 620)
        height: Math.min(parent.height - 48, grid.implicitHeight + 72)
        radius: theme.radius
        color: theme.surface
        border.color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)

        Label {
            id: heading
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.margins: 20
            text: qsTr("Shortcuts")
            font.pixelSize: theme.textSize + 6
            font.bold: true
            color: theme.foreground
        }

        Flickable {
            anchors.top: heading.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 20
            anchors.topMargin: 12
            clip: true
            contentHeight: grid.implicitHeight

            GridLayout {
                id: grid
                width: parent.width
                columns: 2
                columnSpacing: 20
                rowSpacing: 8

                Repeater {
                    model: root.keys.length * 2
                    Label {
                        required property int index
                        readonly property var entry: root.keys[Math.floor(index / 2)]
                        readonly property bool isKey: index % 2 === 0
                        Layout.fillWidth: !isKey
                        text: isKey ? entry[0] : entry[1]
                        wrapMode: isKey ? Text.NoWrap : Text.WordWrap
                        font.family: isKey ? "monospace" : Qt.application.font.family
                        font.bold: isKey
                        color: isKey ? theme.accent : theme.foreground
                    }
                }
            }
        }
    }
}
