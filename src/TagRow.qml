import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// One line of the tag table, or the column headings when header is set.
Item {
    id: root
    property var row: ({})
    property bool header: false
    property bool striped: false
    property bool selected: false
    signal picked()
    signal edit()

    readonly property bool removed: !header && row.removed === true
    readonly property color phiColor: theme.colors.red
    implicitHeight: header ? 32 : 30

    Rectangle {
        anchors.fill: parent
        color: root.header || root.striped ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.04) : "transparent"
    }
    Rectangle {
        anchors.fill: parent
        visible: root.selected || hover.hovered
        color: theme.accent
        opacity: root.selected ? 0.18 : 0.07
    }
    // PHI tags carry a stripe, so they stand out without relying on color
    // alone: the tag text is bold too.
    Rectangle {
        width: 3
        height: parent.height
        visible: !root.header && root.row.phi === true
        color: root.phiColor
    }

    HoverHandler { id: hover; enabled: !root.header }
    TapHandler {
        enabled: !root.header
        onTapped: root.picked()
        onDoubleTapped: root.edit()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        spacing: 12

        Label {
            Layout.preferredWidth: 104
            text: root.header ? qsTr("Tag") : root.row.tag
            font.family: root.header ? Qt.application.font.family : "monospace"
            font.bold: !root.header && root.row.phi === true
            color: root.header ? theme.colors.muted : root.row.phi ? root.phiColor : theme.colors.muted
        }
        Label {
            Layout.preferredWidth: Math.max(150, root.width * 0.24)
            // Indent inside the column, so the columns after it stay aligned.
            leftPadding: root.header ? 0 : (root.row.depth || 0) * 14
            text: root.header ? qsTr("Name") : (root.row.depth > 0 ? "› " : "") + root.row.name
            elide: Text.ElideRight
            color: root.header ? theme.colors.muted : theme.foreground
        }
        Label {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            text: root.header ? qsTr("Original") : root.row.original
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.strikeout: root.removed
            // The new value is what gets shared, so it is the bright one.
            color: theme.colors.muted
        }
        Label {
            Layout.preferredWidth: 84
            text: root.header ? qsTr("Action") : win.actionLabel(root.row.action)
            color: root.header ? theme.colors.muted : win.actionColor(root.row.action)
            font.bold: !root.header && root.row.action !== "keep"
            elide: Text.ElideRight
        }
        Label {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            text: root.header ? qsTr("New value")
                : root.removed ? "—"
                : root.row.changed && root.row.value === "" ? qsTr("(empty)")
                : root.row.value
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.italic: !root.header && root.row.changed && root.row.value === ""
            color: root.header ? theme.colors.muted : root.row.changed ? win.actionColor(root.row.action) : theme.foreground
        }
    }
}
