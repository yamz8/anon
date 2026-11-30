import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// One changed tag: the old value over the new one.
Item {
    id: root
    property var row: ({})
    property bool selected: false
    signal picked()

    implicitHeight: column.implicitHeight + 14

    Rectangle {
        anchors.fill: parent
        visible: root.selected || hover.hovered
        color: theme.accent
        opacity: root.selected ? 0.18 : 0.07
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.1)
    }

    HoverHandler { id: hover }
    TapHandler { onTapped: root.picked() }

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        spacing: 2

        Label {
            Layout.fillWidth: true
            text: "%1  %2".arg(root.row.tag).arg(root.row.name)
            font.bold: true
            color: root.row.phi ? theme.colors.red : theme.foreground
            elide: Text.ElideRight
        }
        Label {
            Layout.fillWidth: true
            visible: !root.row.added
            text: "− " + (root.row.original === "" ? qsTr("(empty)") : root.row.original)
            textFormat: Text.PlainText
            font.family: "monospace"
            color: theme.colors.red
            elide: Text.ElideRight
        }
        Label {
            Layout.fillWidth: true
            text: root.row.removed ? qsTr("+ (removed)")
                : "+ " + (root.row.value === "" ? qsTr("(empty)") : root.row.value)
            textFormat: Text.PlainText
            font.family: "monospace"
            color: root.row.removed ? theme.colors.muted : theme.colors.green
            elide: Text.ElideRight
        }
    }
}
