import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A short message at the bottom of the window. Errors stay longer.
Rectangle {
    id: root
    property bool error: false
    function show(text, isError) {
        label.text = text
        root.error = isError
        hide.interval = isError ? 7000 : 3500
        hide.restart()
        opacity = 1
    }
    objectName: "toast"
    opacity: 0
    visible: opacity > 0
    radius: theme.radius
    color: error ? (theme.colors.red || "#c0392b") : (theme.colors.selection || Qt.alpha(theme.foreground, 0.15))
    border.color: error ? "transparent" : Qt.alpha(theme.foreground, 0.12)
    implicitWidth: Math.min(label.implicitWidth + 40, 640)
    implicitHeight: label.implicitHeight + 24
    Behavior on opacity { NumberAnimation { duration: 160 } }
    Timer { id: hide; onTriggered: root.opacity = 0 }

    Label {
        id: label
        objectName: "toastText"
        anchors.fill: parent
        anchors.margins: 12
        anchors.leftMargin: 20
        anchors.rightMargin: 20
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        color: root.error ? "white" : theme.foreground
    }
}
