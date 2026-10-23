import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A warning across the window that stays until its cause is gone.
Rectangle {
    id: root
    property alias text: label.text
    property color tint: "#f0a35e"

    implicitHeight: label.implicitHeight + 20
    color: Qt.rgba(tint.r, tint.g, tint.b, 0.14)

    Rectangle { width: 3; height: parent.height; color: root.tint }

    Label {
        id: label
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.WordWrap
        color: root.tint
        font.bold: true
    }
}
